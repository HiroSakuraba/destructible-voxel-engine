#include "dve/deformable_ground.hpp"
#include "dve/material_carving.hpp"
#include "dve/camera_rig_weights.hpp"
#include "dve/stylized_fx_recipes.hpp"
#include "dve/xpbd_fracture_cloth.hpp"
#include "dve/game_script.hpp"

#include "dve/game_ui.hpp"
#include "dve/rigged_model.hpp"
#include "dve/gameplay_runtime.hpp"
#include "dve/master_material.hpp"
#include "dve/render/light_kinds.hpp"
#include "dve/render_environment.hpp"
#include "dve/camera_runtime.hpp"
#include "dve/camera_sequence.hpp"
#include "dve/content_source.hpp"
#include "dve/game_save.hpp"
#include "dve/solid_graph_asset.hpp"
#include "dve/surface_marks.hpp"
#include "dve/scene_looks.hpp"
#include "dve/weather_climate.hpp"
#include "dve/weathering.hpp"

#include <algorithm>
#include <atomic>
#include <array>
#include <bit>
#include <chrono>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <memory>
#include <numbers>
#include <set>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>
#include <unordered_map>
#include <utility>
#include <vector>

extern "C" {
#include <lua5.4/lauxlib.h>
#include <lua5.4/lua.h>
#include <lua5.4/lualib.h>
}

namespace dve {

struct GameScriptHost::Impl {
    inline static std::atomic<std::uint64_t> nextScatter{1};
    std::uint64_t scatterRevision = nextScatter++;
    player::StreamPlacements scatter;
    lua_State* L{nullptr};
    GameWorld* world{nullptr};
    std::vector<int> tickRefs;
    std::vector<int> damageRefs;
    std::vector<int> destroyRefs;
    std::vector<int> triggerRefs;
    std::vector<int> lifecycleRefs;
    std::unordered_map<std::string, double> globals;
    std::unordered_map<std::string, Float4> globalVectors;
    // Owned here, not by GameWorld: HUD state is what-to-display, not simulation state, and a
    // gameplay script is the natural thing to drive it ("show an interaction prompt near a
    // door"). A host application would read this back through whatever it uses to render UI;
    // no rendering of it happens anywhere in this codebase yet (see the notes doc).
    ui::GameHudModel hud;
    MaterialLibrary materials;
    RenderEnvironment environment;
    LogSink logSink;
    const ContentSource* content{nullptr};
    // world.on_save / world.on_load handlers by key (registry refs), and the host's handler
    // for world.save_game / load_game / save_exists.
    std::map<std::string, int, std::less<>> saveRefs;
    std::map<std::string, int, std::less<>> loadRefs;
    // Named timers (world.timer_handler / schedule_*_named): the handler is looked up by name
    // when the timer fires, and the payload is plain data, so both survive a save/load.
    struct NamedTimer {
        std::string handler;
        int dataRef{LUA_NOREF};
        bool repeating{};
    };
    std::map<std::string, int, std::less<>> timerHandlers;
    std::map<std::uint64_t, NamedTimer> namedTimers;
    GameScriptHost::SaveRequestHandler saveRequests;
    GameScriptHost::LevelRequestHandler levelRequests;
    GameScriptHost::DataStore dataStore;
    std::string level; std::vector<std::byte> levelData;
    bool subtitlesEnabled{true};
    ui::HudCanvas canvas; std::vector<std::pair<std::string, std::string>> fonts;
    std::vector<ScriptSoundCommand> sounds; std::uint64_t nextSound{1};
    std::vector<std::string> pictures; std::string land; bool quit{};
    struct Shape { std::shared_ptr<const CookedVoxelAsset> asset; Float3 size{}; }; std::map<std::string, Shape, std::less<>> shapes; // world.make_voxels
    std::unique_ptr<DeformableGround> deformableGround; // world.ground_* (GroundsJS)
    std::unique_ptr<CarvingStock> carvingStock;         // world.carve_* (cutrail)
    std::unique_ptr<WeightedCameraRig> weightedCameraRig; // world.camera_rig_* (bloodgrip)
    std::unique_ptr<FireworksEffectSystem> fireworks;     // world.fireworks_* (wobble-fx)
    std::unique_ptr<XpbdClothMesh> xpbdCloth;             // world.cloth_* (physika)
};

namespace {

// The registered Lua function refs live in the Impl this global-ish registry key points at;
// every bound C function reaches the world/impl through the Lua state itself (not a C++
// global), so multiple independent GameScriptHost/lua_State pairs remain possible later even
// though nothing in this codebase creates more than one today.
GameScriptHost::Impl* impl_from_state(lua_State* L) {
    lua_getfield(L, LUA_REGISTRYINDEX, "__dve_host_impl");
    auto* impl = static_cast<GameScriptHost::Impl*>(lua_touserdata(L, -1));
    lua_pop(L, 1);
    return impl;
}
GameWorld& world_from_state(lua_State* L) { return *impl_from_state(L)->world; }

const char* lifecycle_kind_name(GameLifecycleEventKind kind) noexcept {
    switch (kind) {
    case GameLifecycleEventKind::Spawn: return "spawn";
    case GameLifecycleEventKind::Enable: return "enable";
    case GameLifecycleEventKind::Disable: return "disable";
    case GameLifecycleEventKind::OverlapBegin: return "overlap_begin";
    case GameLifecycleEventKind::OverlapEnd: return "overlap_end";
    case GameLifecycleEventKind::Destroy: return "destroy";
    case GameLifecycleEventKind::ComponentAdded: return "component_added";
    case GameLifecycleEventKind::ComponentRemoved: return "component_removed";
    case GameLifecycleEventKind::ComponentEnabled: return "component_enabled";
    case GameLifecycleEventKind::ComponentDisabled: return "component_disabled";
    case GameLifecycleEventKind::PoolAcquire: return "pool_acquire";
    case GameLifecycleEventKind::PoolRelease: return "pool_release";
    }
    return "unknown";
}

[[nodiscard]] Float3 check_float3(lua_State* L, int startIndex) {
    return Float3{
        static_cast<float>(luaL_checknumber(L, startIndex)),
        static_cast<float>(luaL_checknumber(L, startIndex + 1)),
        static_cast<float>(luaL_checknumber(L, startIndex + 2))};
}

// Pushes exactly one value: a new table {x=,y=,z=}. Stack-balanced on its own, so a caller
// can immediately lua_setfield() it into a parent table or leave it as a return value.
void push_float3_table(lua_State* L, Float3 value) {
    lua_newtable(L);
    lua_pushnumber(L, value.x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, value.y); lua_setfield(L, -2, "y");
    lua_pushnumber(L, value.z); lua_setfield(L, -2, "z");
}

void push_float4_table(lua_State* L, Float4 value) {
    lua_newtable(L);
    lua_pushnumber(L, value.x); lua_setfield(L, -2, "x"); lua_pushnumber(L, value.x); lua_rawseti(L, -2, 1);
    lua_pushnumber(L, value.y); lua_setfield(L, -2, "y"); lua_pushnumber(L, value.y); lua_rawseti(L, -2, 2);
    lua_pushnumber(L, value.z); lua_setfield(L, -2, "z"); lua_pushnumber(L, value.z); lua_rawseti(L, -2, 3);
    lua_pushnumber(L, value.w); lua_setfield(L, -2, "w"); lua_pushnumber(L, value.w); lua_rawseti(L, -2, 4);
}


void push_component_value(lua_State* L, const ComponentValue& value) {
    std::visit([&](const auto& item) {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, bool>) lua_pushboolean(L, item);
        else if constexpr (std::is_same_v<T, std::int64_t>) lua_pushinteger(L, static_cast<lua_Integer>(item));
        else if constexpr (std::is_same_v<T, double>) lua_pushnumber(L, item);
        else if constexpr (std::is_same_v<T, std::string>) lua_pushlstring(L, item.data(), item.size());
        else if constexpr (std::is_same_v<T, Float3>) push_float3_table(L, item);
        else if constexpr (std::is_same_v<T, Quaternion>) {
            lua_newtable(L);
            lua_pushnumber(L, item.x); lua_setfield(L, -2, "x");
            lua_pushnumber(L, item.y); lua_setfield(L, -2, "y");
            lua_pushnumber(L, item.z); lua_setfield(L, -2, "z");
            lua_pushnumber(L, item.w); lua_setfield(L, -2, "w");
        }
    }, value);
}

std::optional<ComponentValue> component_value_from_lua(lua_State* L, int index) {
    index = lua_absindex(L, index);
    if (lua_isboolean(L, index)) return ComponentValue{lua_toboolean(L, index) != 0};
    if (lua_isinteger(L, index)) return ComponentValue{static_cast<std::int64_t>(lua_tointeger(L, index))};
    if (lua_isnumber(L, index)) return ComponentValue{static_cast<double>(lua_tonumber(L, index))};
    if (lua_isstring(L, index)) {
        std::size_t size{};
        const char* text = lua_tolstring(L, index, &size);
        return ComponentValue{std::string(text ? text : "", size)};
    }
    if (!lua_istable(L, index)) return std::nullopt;
    const auto field = [&](const char* name) -> std::optional<float> {
        lua_getfield(L, index, name);
        std::optional<float> result;
        if (lua_isnumber(L, -1)) result = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
        return result;
    };
    const auto x = field("x");
    const auto y = field("y");
    const auto z = field("z");
    if (!x || !y || !z) return std::nullopt;
    const auto w = field("w");
    if (w) return ComponentValue{Quaternion{*x, *y, *z, *w}};
    return ComponentValue{Float3{*x, *y, *z}};
}

void push_component_table(lua_State* L, const Component& component) {
    lua_newtable(L);
    lua_pushinteger(L, static_cast<lua_Integer>(component.id)); lua_setfield(L, -2, "id");
    lua_pushlstring(L, component.type.data(), component.type.size()); lua_setfield(L, -2, "type");
    lua_pushboolean(L, component.enabled); lua_setfield(L, -2, "enabled");
    lua_newtable(L);
    for (const auto& [name, value] : component.properties) {
        push_component_value(L, value);
        lua_setfield(L, -2, name.c_str());
    }
    lua_setfield(L, -2, "properties");
}

void report_callback_error(lua_State* L, const char* what) {
    const char* message = lua_tostring(L, -1);
    GameScriptHost::Impl* impl = impl_from_state(L);
    if (impl && impl->logSink) impl->logSink(true, std::string(what) + ": " + (message ? message : "unknown Lua error"));
    else std::fprintf(stderr, "[lua %s error] %s\n", what, message ? message : "unknown Lua error");
    lua_pop(L, 1);
}

int l_find_by_name(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const auto id = world_from_state(L).find_by_name(name);
    if (!id) { lua_pushnil(L); return 1; }
    lua_pushinteger(L, static_cast<lua_Integer>(*id));
    return 1;
}

int l_find_by_tag(lua_State* L) {
    const char* tag = luaL_checkstring(L, 1);
    const auto ids = world_from_state(L).find_by_tag(tag);
    lua_newtable(L);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        lua_pushinteger(L, static_cast<lua_Integer>(ids[i]));
        lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    return 1;
}

int l_find_by_group(lua_State* L) {
    const char* group = luaL_checkstring(L, 1);
    const auto ids = world_from_state(L).find_by_group(group);
    lua_newtable(L);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        lua_pushinteger(L, static_cast<lua_Integer>(ids[i]));
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1U));
    }
    return 1;
}

int l_find_by_layer(lua_State* L) {
    const auto layer = static_cast<std::uint32_t>(luaL_checkinteger(L, 1));
    const auto ids = world_from_state(L).find_by_layer(layer);
    lua_newtable(L);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        lua_pushinteger(L, static_cast<lua_Integer>(ids[i]));
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1U));
    }
    return 1;
}

int l_is_enabled(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, world_from_state(L).is_enabled(id));
    return 1;
}

int l_set_enabled(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, world_from_state(L).set_enabled(id, lua_toboolean(L, 2) != 0));
    return 1;
}


int l_find_by_component(lua_State* L) {
    const char* type = luaL_checkstring(L, 1);
    const auto ids = world_from_state(L).find_by_component(type);
    lua_newtable(L);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        lua_pushinteger(L, static_cast<lua_Integer>(ids[i]));
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1U));
    }
    return 1;
}

int l_get_components(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const auto* components = world_from_state(L).components(id);
    if (!components) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    for (std::size_t i = 0; i < components->size(); ++i) {
        push_component_table(L, (*components)[i]);
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1U));
    }
    return 1;
}

int l_get_component(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const auto componentId = static_cast<ComponentId>(luaL_checkinteger(L, 2));
    const Component* component = world_from_state(L).component(id, componentId);
    if (!component) { lua_pushnil(L); return 1; }
    push_component_table(L, *component);
    return 1;
}

int l_add_component(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    Component component;
    component.type = luaL_checkstring(L, 2);
    if (lua_istable(L, 3)) {
        const int properties = lua_absindex(L, 3);
        lua_pushnil(L);
        while (lua_next(L, properties) != 0) {
            if (!lua_isstring(L, -2)) return luaL_error(L, "component property keys must be strings");
            std::size_t keySize{};
            const char* key = lua_tolstring(L, -2, &keySize);
            auto value = component_value_from_lua(L, -1);
            if (!value) return luaL_error(L, "unsupported component property value");
            component.properties.emplace(std::string(key, keySize), std::move(*value));
            lua_pop(L, 1);
        }
    }
    if (!lua_isnoneornil(L, 4)) component.enabled = lua_toboolean(L, 4) != 0;
    std::string error;
    Component* added = world_from_state(L).add_component(id, std::move(component), &error);
    if (!added) {
        lua_pushnil(L);
        lua_pushlstring(L, error.data(), error.size());
        return 2;
    }
    lua_pushinteger(L, static_cast<lua_Integer>(added->id));
    return 1;
}

int l_set_component_property(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const auto componentId = static_cast<ComponentId>(luaL_checkinteger(L, 2));
    const char* property = luaL_checkstring(L, 3);
    auto value = component_value_from_lua(L, 4);
    if (!value) {
        lua_pushboolean(L, 0);
        lua_pushstring(L, "unsupported component property value");
        return 2;
    }
    std::string error;
    const bool success = world_from_state(L).set_component_property(
        id, componentId, property, std::move(*value), &error);
    lua_pushboolean(L, success);
    if (!success) { lua_pushlstring(L, error.data(), error.size()); return 2; }
    return 1;
}

int l_remove_component(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const auto componentId = static_cast<ComponentId>(luaL_checkinteger(L, 2));
    lua_pushboolean(L, world_from_state(L).remove_component(id, componentId));
    return 1;
}

int l_set_component_enabled(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const auto componentId = static_cast<ComponentId>(luaL_checkinteger(L, 2));
    lua_pushboolean(L, world_from_state(L).set_component_enabled(
        id, componentId, lua_toboolean(L, 3) != 0));
    return 1;
}

int l_get_position(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const auto pos = world_from_state(L).position(id);
    if (!pos) { lua_pushnil(L); return 1; }
    push_float3_table(L, *pos);
    return 1;
}

int l_set_position(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const Float3 pos = check_float3(L, 2);
    lua_pushboolean(L, world_from_state(L).set_position(id, pos));
    return 1;
}

// Rotation is exposed to Lua as Euler angles in degrees (matching the editor's own inspector
// convention), converted to/from the quaternion GameWorld actually works in, rather than
// asking script authors to construct quaternions by hand.
int l_get_rotation(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const auto t = world_from_state(L).transform(id);
    if (!t) { lua_pushnil(L); return 1; }
    constexpr float kDegreesPerRadian = 57.29577951308232F;
    push_float3_table(L, multiply(quaternion_to_euler_xyz(t->rotation), kDegreesPerRadian));
    return 1;
}

int l_set_rotation(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    constexpr float kRadiansPerDegree = 0.017453292519943295F;
    const Float3 degrees = check_float3(L, 2);
    const Quaternion rotation = quaternion_from_euler_xyz(multiply(degrees, kRadiansPerDegree));
    lua_pushboolean(L, world_from_state(L).set_rotation(id, rotation));
    return 1;
}

// world.get_middle(id) and world.set_middle(id, x, y, z [, rx, ry, rz]): where the middle of an object is, and
// placing (and turning, in degrees as set_rotation) it by that middle instead of by its origin.
int l_get_middle(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    GameWorld& world = world_from_state(L);
    const auto at = world.transform(id);
    const auto local = world.local_middle(id);
    if (!at || !local) { lua_pushnil(L); return 1; }
    const Float3 turned = rotate(at->rotation, *local);
    push_float3_table(L, Float3{at->position.x + turned.x, at->position.y + turned.y, at->position.z + turned.z});
    return 1;
}

int l_set_middle(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const Float3 middle = check_float3(L, 2);
    GameWorld& world = world_from_state(L);
    const auto at = world.transform(id);
    const auto local = world.local_middle(id);
    bool placed = at && local;
    if (placed) {
        const bool turn = !lua_isnoneornil(L, 5);
        const Quaternion rotation = turn ? quaternion_from_euler_xyz(multiply(check_float3(L, 5), 0.017453292519943295F)) : at->rotation;
        const Float3 turned = rotate(rotation, *local);
        placed = !turn || world.set_rotation(id, rotation);
        if (placed && !world.set_position(id, {middle.x - turned.x, middle.y - turned.y, middle.z - turned.z})) {
            if (turn) (void)world.set_rotation(id, at->rotation); // not half-placed
            placed = false;
        }
    }
    lua_pushboolean(L, placed);
    return 1;
}

int l_get_velocity(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const auto v = world_from_state(L).linear_velocity(id);
    if (!v) { lua_pushnil(L); return 1; }
    push_float3_table(L, *v);
    return 1;
}

int l_set_velocity(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const Float3 v = check_float3(L, 2);
    lua_pushboolean(L, world_from_state(L).set_linear_velocity(id, v));
    return 1;
}

int l_apply_impulse(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const Float3 impulse = check_float3(L, 2);
    lua_pushboolean(L, world_from_state(L).apply_impulse(id, impulse));
    return 1;
}

int l_apply_force(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const Float3 force = check_float3(L, 2);
    lua_pushboolean(L, world_from_state(L).apply_force(id, force));
    return 1;
}

int l_damage_sphere(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const Float3 center = check_float3(L, 2);
    const float radius = static_cast<float>(luaL_checknumber(L, 5));
    const auto removed = world_from_state(L).damage_sphere(id, center, radius);
    if (!removed) { lua_pushnil(L); return 1; }
    lua_pushinteger(L, static_cast<lua_Integer>(*removed));
    return 1;
}

int push_ground(lua_State* L, const GroundSample& s) {
    if (!s.hit) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    const auto number = [L](const char* key, double value) {
        lua_pushnumber(L, value);
        lua_setfield(L, -2, key);
    };
    lua_pushinteger(L, static_cast<lua_Integer>(s.cell.objectId)); lua_setfield(L, -2, "id");
    push_float3_table(L, s.position); lua_setfield(L, -2, "position");
    push_float3_table(L, s.normal); lua_setfield(L, -2, "normal");
    number("material", s.material);
    number("kind", static_cast<int>(s.step.kind));
    number("film", s.film);
    number("soak", s.soak);
    number("wet", s.wet);
    number("puddle", s.puddleMeters);
    number("traffic", s.traffic);
    number("headingCos2", s.headingCos2);
    number("headingSin2", s.headingSin2);
    number("sink", s.sinkMeters);
    number("compaction", s.compaction);
    number("snow", static_cast<int>(s.snow));
    number("snowDepth", s.snowDepthMeters);
    return 1;
}

float ground_number(lua_State* L, int index, float fallback, float low, float high) {
    const float value = static_cast<float>(luaL_optnumber(L, index, fallback));
    luaL_argcheck(L, std::isfinite(value) && value >= low && value <= high, index, "ground value outside range");
    return value;
}

int l_ground_at(lua_State* L) {
    return push_ground(L, world_from_state(L).ground_at(check_float3(L, 1), ground_number(L, 4, 1.5F, 0.01F, 100.F)));
}

int l_ground_step(lua_State* L) {
    GroundStep step;
    step.worldPosition = check_float3(L, 1);
    step.heading = {ground_number(L, 4, 0, -1, 1), 0, ground_number(L, 5, 1, -1, 1)};
    step.massKg = ground_number(L, 6, 75, 0.1F, 1000000.F);
    step.worldVelocity.y = -ground_number(L, 7, 0, 0, 100);
    step.footLength = ground_number(L, 8, 0.27F, 0.01F, 10.F);
    step.footWidth = ground_number(L, 9, std::min(step.footLength, 0.1F), 0.01F, step.footLength);
    return push_ground(L, world_from_state(L).ground_step(step));
}

int apply_ground_weather(lua_State* L, bool transition) {
    const std::string_view name = luaL_checkstring(L,1);
    GroundWeatherSegment weather{};
    unsigned duration = 60;
    const char* sky = "calm";
    if (name == "rain") { weather = {0,180,0,10,0}; sky = "rain"; }
    else if (name == "storm") { weather = {0,255,0,8,0}; sky = "storm"; }
    else if (name == "snow") { weather = {0,0,255,-6,0}; duration = 1800; }
    else if (name == "thaw") { weather = {0,0,0,12,180}; duration = 3600; }
    else if (name == "dry") { weather = {0,0,0,24,255}; duration = 86400; }
    else return luaL_argerror(L,1,"expected dry, rain, storm, snow or thaw");
    if (transition) {
        world_from_state(L).ground_transition(weather,ground_number(L,2,10,0,86400));
        return 0;
    }
    const auto seconds = static_cast<unsigned>(ground_number(L,2,static_cast<float>(duration),0,86400));
    auto& settings = impl_from_state(L)->environment.weather;
    settings.sky = find_weather_sky(sky).value_or(0U);
    settings.rain = weather.rain / 255.F;
    world_from_state(L).ground_preview(weather,seconds);
    return 0;
}

int l_ground_preset(lua_State* L) { return apply_ground_weather(L,false); }
int l_ground_transition(lua_State* L) { return apply_ground_weather(L,true); }

int l_ground_finish(lua_State* L) {
    world_from_state(L).ground_finish({ground_number(L,1,0.2F,0,1),ground_number(L,2,0.15F,0,1),
                                       ground_number(L,3,0.1F,0,1),ground_number(L,4,0.8F,0,1)});
    return 0;
}

int l_ground_blend(lua_State* L) {
    const float amount = ground_number(L,1,0.75F,0,1);
    Float3 seam{};
    if (!lua_isnoneornil(L,2)) {
        const float x = ground_number(L,2,0,-1e5F,1e5F);
        const float z = ground_number(L,3,0,-1e5F,1e5F);
        const float yaw = ground_number(L,4,0,-360,360)*0.01745329252F;
        const float width = ground_number(L,5,0.5F,0.01F,1000);
        seam.x = std::cos(yaw)/width;
        seam.y = -std::sin(yaw)/width;
        seam.z = -x*seam.x-z*seam.y;
    }
    world_from_state(L).ground_blend(amount,seam);
    return 0;
}

// Generate before instancing so the first prop cannot intercept the next placement ray.
int l_ground_scatter(lua_State* L) {
    luaL_checktype(L,1,LUA_TTABLE);
    const auto option = [L](const char* key, float fallback, float low, float high) {
        lua_getfield(L,1,key);
        const float value = ground_number(L,-1,fallback,low,high);
        lua_pop(L,1);
        return value;
    };
    const Float3 center{option("x",0,-1e5F,1e5F),option("y",0,-1e5F,1e5F),option("z",0,-1e5F,1e5F)};
    const float radius = option("radius",2,0.01F,1000);
    const float spacing = option("spacing",0.25F,0,1000);
    const float probe = option("probe",4,0.01F,100);
    const float slope = std::cos(option("slope",35,0,90)*0.01745329252F);
    const float maxWater = option("water",0.005F,0,100);
    const float traffic = option("traffic",1,0,1);
    const float minScale = option("min_scale",0.8F,0.001F,100);
    const float maxScale = option("max_scale",std::max(minScale,1.2F),minScale,100);
    const int kind = static_cast<int>(option("kind",-1,-1,255));
    const int count = static_cast<int>(option("count",32,0,512));
    auto state = static_cast<std::uint32_t>(option("seed",1,0,16777215));
    auto random = [&]() {
        state = state*1664525U + 1013904223U;
        return static_cast<float>(state >> 8U) / 16777216.F;
    };
    std::array<Float3,512> points{};
    int accepted = 0;
    lua_createtable(L,count,0);
    for (int i=0; i<count*16 && accepted<count; ++i) {
        const float dx = 2*random()-1, dz = 2*random()-1;
        if (dx*dx+dz*dz>1) continue;
        const Float3 p{center.x+radius*dx,center.y,center.z+radius*dz};
        if (std::any_of(points.begin(),points.begin()+accepted,[&](Float3 q) {
            const float x = p.x-q.x, z = p.z-q.z;
            return x*x+z*z < spacing*spacing;
        })) continue;
        const auto hit = world_from_state(L).ground_at(p,probe);
        if (!hit.hit || hit.normal.y<slope || hit.puddleMeters>maxWater || hit.traffic>traffic ||
            (kind>=0 && static_cast<int>(hit.step.kind)!=kind)) continue;
        points[accepted++] = hit.position;
        push_ground(L,hit);
        lua_pushnumber(L,360*random()); lua_setfield(L,-2,"yaw");
        lua_pushnumber(L,minScale+(maxScale-minScale)*random()); lua_setfield(L,-2,"scale");
        lua_rawseti(L,-2,accepted);
    }
    return 1;
}

int l_ground_area(lua_State* L) {
    const auto p = check_float3(L,1);
    const float pitch = ground_number(L,6,0.1F,0.025F,1.F);
    const float radius = ground_number(L,4,std::min(3.F,pitch*64),0.01F,pitch*64);
    world_from_state(L).ground_area(p,radius,ground_number(L,5,0.55F,0.F,10.F),pitch);
    return 0;
}

int l_ground_drag(lua_State* L) {
    const auto a=check_float3(L,1), b=check_float3(L,4);
    luaL_argcheck(L,std::hypot(a.x-b.x,a.z-b.z)<=32.F,4,"split drags over 32 metres");
    world_from_state(L).ground_drag(a,b,ground_number(L,7,0.2F,0.05F,0.8F),ground_number(L,8,400,1,10000));
    return 0;
}
int l_ground_tire(lua_State* L) {
    const auto a=check_float3(L,1), b=check_float3(L,4);
    luaL_argcheck(L,std::hypot(a.x-b.x,a.z-b.z)<=32.F,4,"split tracks over 32 metres");
    world_from_state(L).ground_tire(a,b,ground_number(L,7,0.2F,0.05F,0.8F),ground_number(L,8,400,1,10000));
    return 0;
}

int l_ground_clear(lua_State* L) {
    auto* host = impl_from_state(L);
    host->scatter.instances.clear();
    host->scatterRevision = host->nextScatter++;
    return 0;
}

// Shared render-only props. The script host owns prototypes for the life of the scene.
int l_ground_instance(lua_State* L) {
    const char* path=luaL_checkstring(L,1);
    const auto position=check_float3(L,2);
    const float yaw=ground_number(L,5,0,-360,360)*0.01745329252F;
    const float scale=ground_number(L,6,1,0.001F,100);
    auto* host=impl_from_state(L);
    auto& scatter=host->scatter;
    if (scatter.instances.size()>=16384) return luaL_error(L,"ground instance limit reached");
    auto found=scatter.prototypes.find(path);
    if (found==scatter.prototypes.end()) {
        if (scatter.prototypes.size()>=128) return luaL_error(L,"ground prototype limit reached");
        PolygonAssetReadResult asset;
        if (host->content) {
            ContentError error;
            auto bytes=host->content->read(path,&error);
            if (!bytes) { lua_pushnil(L); lua_pushstring(L,error.message.c_str()); return 2; }
            asset=read_dmesh(*bytes);
        } else asset=read_dmesh(std::filesystem::path(path));
        if (!asset) { lua_pushnil(L); lua_pushstring(L,asset.error.c_str()); return 2; }
        found=scatter.prototypes.emplace(path,std::move(asset.asset)).first;
    }
    const auto hit=host->world->ground_at(position);
    if (!hit.hit) { lua_pushnil(L); lua_pushliteral(L,"no supporting ground"); return 2; }
    const auto transform=make_rigid_transform(position,quaternion_from_euler_xyz({0,yaw,0}));
    scatter.instances.push_back({(1ULL<<62U)+scatter.instances.size(),&found->second,transform,
                                 {scale,scale,scale},{1,1,1},hit.cell});
    lua_pushinteger(L,static_cast<lua_Integer>(scatter.instances.size()));
    return 1;
}

int l_ground_weather(lua_State* L) {
    GroundWeatherSegment w;
    w.rain = static_cast<std::uint8_t>(255 * ground_number(L, 1, 0, 0, 1));
    w.snowfall = static_cast<std::uint8_t>(255 * ground_number(L, 2, 0, 0, 1));
    w.airCelsius = static_cast<std::int8_t>(ground_number(L, 3, 5, -100, 100));
    w.sun = static_cast<std::uint8_t>(255 * ground_number(L, 4, 0, 0, 1));
    world_from_state(L).ground_weather(w);
    return 0;
}

int l_ground_patch(lua_State* L) {
    world_from_state(L).ground_patch(check_float3(L, 1), static_cast<int>(ground_number(L, 4, 8, 0, 32)));
    return 0;
}

int l_ground_traffic(lua_State* L) {
    world_from_state(L).ground_traffic(check_float3(L, 1), ground_number(L, 4, 1, 0, 1));
    return 0;
}

// world.shatter(id, x,y,z, radius[, {pieces=, speed=, up=, life=, gravity=, jagged=, seed=}]) -> cubes broken off, or nil
// world.set_near_fade(id, meters): the object shrinks away as the camera comes near.
int l_set_near_fade(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, world_from_state(L).set_near_fade(id, static_cast<float>(luaL_checknumber(L, 2))));
    return 1;
}
int l_shatter(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const Float3 center = check_float3(L, 2);
    const float radius = static_cast<float>(luaL_checknumber(L, 5));
    GameWorld::ShatterSettings s;
    if (lua_istable(L, 6)) {
        const auto number = [&](const char* key, float fallback) { lua_getfield(L, 6, key); const float v = static_cast<float>(luaL_optnumber(L, -1, fallback)); lua_pop(L, 1); return std::isfinite(v) ? v : fallback; };
        s.pieces = static_cast<std::uint32_t>(std::clamp(number("pieces", 24.0F), 1.0F, 64.0F)); s.speed = std::clamp(number("speed", s.speed), 0.0F, 100.0F); s.up = std::clamp(number("up", s.up), -5.0F, 5.0F);
        s.lifetime = std::clamp(number("life", s.lifetime), 0.1F, 30.0F); s.gravity = std::clamp(number("gravity", s.gravity), -100.0F, 100.0F); s.jagged = std::clamp(number("jagged", s.jagged), 0.0F, 2.0F);
        s.seed = static_cast<std::uint32_t>(std::clamp(number("seed", 1.0F), 0.0F, 1.0e9F));
        s.nearFade = std::clamp(number("near_fade", s.nearFade), 0.0F, 1000.0F);
    }
    const auto removed = world_from_state(L).shatter(id, center, radius, s);
    if (!removed) { lua_pushnil(L); return 1; }
    lua_pushinteger(L, static_cast<lua_Integer>(*removed));
    return 1;
}

int l_raycast(lua_State* L) {
    const Float3 origin = check_float3(L, 1);
    const Float3 direction = check_float3(L, 4);
    const float maxDistance = static_cast<float>(luaL_checknumber(L, 7));
    const auto hit = world_from_state(L).raycast(origin, direction, maxDistance);
    if (!hit) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    lua_pushinteger(L, static_cast<lua_Integer>(hit->objectId)); lua_setfield(L, -2, "id");
    push_float3_table(L, hit->worldPosition); lua_setfield(L, -2, "position");
    push_float3_table(L, hit->worldNormal); lua_setfield(L, -2, "normal");
    lua_pushnumber(L, hit->distance); lua_setfield(L, -2, "distance");
    lua_pushinteger(L, hit->material); lua_setfield(L, -2, "material");
    if (!hit->bone.empty()) { lua_pushlstring(L, hit->bone.data(), hit->bone.size()); lua_setfield(L, -2, "bone"); }
    return 1;
}

// --- rigged models (.dverig) -----------------------------------------------------------------

int rig_failed(lua_State* L, const std::string& message) {
    lua_pushnil(L);
    lua_pushlstring(L, message.data(), message.size());
    return 2;
}

double read_number_field(lua_State* L, int tableIndex, const char* field, double defaultValue);
bool read_bool_field(lua_State* L, int tableIndex, const char* field, bool defaultValue);

// The rig of the object in argument 1, or null.
RigInstance* rig_argument(lua_State* L) { return world_from_state(L).rig(static_cast<GameObjectId>(luaL_checkinteger(L, 1))); }

int l_rig_info(lua_State* L) {
    const RigInstance* rig = rig_argument(L);
    if (!rig) return rig_failed(L, "the object has no rig");
    const RiggedModelAsset& model = rig->model();
    lua_newtable(L);
    lua_newtable(L);
    for (std::size_t i = 0; i < model.skeleton.bones.size(); ++i) {
        lua_pushstring(L, model.skeleton.bones[i].name.c_str());
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1U));
    }
    lua_setfield(L, -2, "bones");
    lua_newtable(L);
    for (const RiggedClip& clip : model.clips) { lua_pushnumber(L, clip.clip.durationSeconds); lua_setfield(L, -2, clip.clip.name.c_str()); }
    lua_setfield(L, -2, "clips");
    lua_newtable(L);
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        lua_pushstring(L, model.parts[i].name.c_str());
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1U));
    }
    lua_setfield(L, -2, "parts");
    return 1;
}

int rig_axis_offset(lua_State* L, bool turn) {
    RigInstance* rig = rig_argument(L);
    const char* name = luaL_checkstring(L, 2);
    const auto amount = static_cast<float>(luaL_checknumber(L, 3));
    const char* axis = luaL_optstring(L, 4, "y");
    if (!rig) return rig_failed(L, "the object has no rig");
    const auto bone = find_bone(rig->model().skeleton, name);
    if (!bone) return rig_failed(L, std::string("the rig has no bone '") + name + "'");
    const char letter = axis[0] != '\0' && axis[1] == '\0' ? axis[0] : '?';
    if (letter != 'x' && letter != 'y' && letter != 'z') return rig_failed(L, "the axis must be x, y or z");
    const Float3 direction{letter == 'x' ? 1.0F : 0.0F, letter == 'y' ? 1.0F : 0.0F, letter == 'z' ? 1.0F : 0.0F};
    BoneOffset offset = rig->bone_offset(*bone);
    if (turn) offset.rotation = quaternion_from_axis_angle(direction, std::remainder(amount, 360.0F) * (std::numbers::pi_v<float> / 180.0F));
    else offset.translation = multiply(direction, amount);
    if (!rig->set_bone_offset(*bone, offset)) return rig_failed(L, "the amount must be a finite number");
    lua_pushboolean(L, 1);
    return 1;
}
int l_rig_turn(lua_State* L) { return rig_axis_offset(L, true); }
int l_rig_slide(lua_State* L) { return rig_axis_offset(L, false); }

int l_rig_scale(lua_State* L) {
    RigInstance* rig = rig_argument(L);
    const char* name = luaL_checkstring(L, 2);
    const Float3 scale = check_float3(L, 3);
    if (!rig) return rig_failed(L, "the object has no rig");
    const auto bone = find_bone(rig->model().skeleton, name);
    if (!bone) return rig_failed(L, std::string("the rig has no bone '") + name + "'");
    BoneOffset offset = rig->bone_offset(*bone);
    offset.scale = scale;
    if (!rig->set_bone_offset(*bone, offset)) return rig_failed(L, "the scale must be finite numbers");
    lua_pushboolean(L, 1);
    return 1;
}

int l_rig_reset(lua_State* L) {
    RigInstance* rig = rig_argument(L);
    const char* name = luaL_optstring(L, 2, nullptr);
    if (!rig) return rig_failed(L, "the object has no rig");
    if (name) {
        const auto bone = find_bone(rig->model().skeleton, name);
        if (!bone) return rig_failed(L, std::string("the rig has no bone '") + name + "'");
        (void)rig->set_bone_offset(*bone, {});
    } else for (std::size_t i = 0; i < rig->model().skeleton.bones.size(); ++i) (void)rig->set_bone_offset(static_cast<BoneIndex>(i), {});
    lua_pushboolean(L, 1);
    return 1;
}

// World position and local axes of a bone as posed now.
int l_rig_bone(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const char* name = luaL_checkstring(L, 2);
    RigInstance* rig = world_from_state(L).rig(id);
    if (!rig) return rig_failed(L, "the object has no rig");
    const auto bone = find_bone(rig->model().skeleton, name);
    if (!bone) return rig_failed(L, std::string("the rig has no bone '") + name + "'");
    const auto world = world_from_state(L).transform(id);
    const AffineTransform pose = compose_affine(make_affine(world.value_or(RigidTransform{})), rig->model_pose()[*bone]);
    lua_newtable(L);
    push_float3_table(L, pose.origin); lua_setfield(L, -2, "position");
    push_float3_table(L, normalize(pose.x)); lua_setfield(L, -2, "x_axis");
    push_float3_table(L, normalize(pose.y)); lua_setfield(L, -2, "y_axis");
    push_float3_table(L, normalize(pose.z)); lua_setfield(L, -2, "z_axis");
    return 1;
}

int l_rig_spring(lua_State* L) {
    RigInstance* rig = rig_argument(L);
    const char* name = luaL_checkstring(L, 2);
    if (!lua_istable(L, 3) && !lua_isnoneornil(L, 3) && !lua_isboolean(L, 3))
        return rig_failed(L, "rig_spring takes a table of settings, true, or false to still the bone");
    std::optional<RigSpring> spring;
    if (lua_istable(L, 3) || lua_isnoneornil(L, 3) || lua_toboolean(L, 3)) spring.emplace();
    if (spring && lua_istable(L, 3)) {
        const auto read = [L](const char* key, float fallback) { return static_cast<float>(read_number_field(L, 3, key, fallback)); };
        spring->stiffness = read("stiffness", spring->stiffness);
        spring->damping = read("damping", spring->damping);
        spring->gravity = read("gravity", spring->gravity);
        spring->inherit = read("inherit", spring->inherit);
        spring->flutter = read("flutter", spring->flutter);
        spring->limitDegrees = read("limit", spring->limitDegrees);
    }
    if (!rig) return rig_failed(L, "the object has no rig");
    const auto bone = find_bone(rig->model().skeleton, name);
    if (!bone) return rig_failed(L, std::string("the rig has no bone '") + name + "'");
    if (!rig->set_spring(*bone, spring)) return rig_failed(L, "spring values must be finite numbers");
    lua_pushboolean(L, 1);
    return 1;
}

int l_rig_play(lua_State* L) {
    RigInstance* rig = rig_argument(L);
    const char* clip = luaL_checkstring(L, 2);
    RigPlayOptions options;
    if (!lua_isnoneornil(L, 3)) {
        luaL_checktype(L, 3, LUA_TTABLE);
        options.loop = read_bool_field(L, 3, "loop", false);
        options.speed = static_cast<float>(read_number_field(L, 3, "speed", 1.0));
        options.weight = static_cast<float>(read_number_field(L, 3, "weight", 1.0));
        options.fadeSeconds = static_cast<float>(read_number_field(L, 3, "fade", 0.0));
        lua_getfield(L, 3, "time");
        if (!lua_isnil(L, -1)) options.time = static_cast<float>(luaL_checknumber(L, -1));
        lua_pop(L, 1);
    }
    if (!rig) return rig_failed(L, "the object has no rig");
    std::string error;
    if (!rig->play(clip, options, &error)) return rig_failed(L, error);
    lua_pushboolean(L, 1);
    return 1;
}

int l_rig_stop(lua_State* L) {
    RigInstance* rig = rig_argument(L);
    const char* clip = luaL_optstring(L, 2, "");
    const auto fade = static_cast<float>(luaL_optnumber(L, 3, 0.0));
    if (!rig) return rig_failed(L, "the object has no rig");
    lua_pushinteger(L, static_cast<lua_Integer>(rig->stop(clip, fade)));
    return 1;
}

int l_rig_clip(lua_State* L) {
    const RigInstance* rig = rig_argument(L);
    const char* clip = luaL_checkstring(L, 2);
    const RigLayerState* layer = rig ? rig->layer(clip) : nullptr;
    if (!layer) { lua_pushnil(L); return 1; }
    float duration = 0.0F;
    for (const RiggedClip& entry : rig->model().clips) if (entry.clip.name == clip) duration = entry.clip.durationSeconds;
    lua_newtable(L);
    lua_pushnumber(L, layer->time); lua_setfield(L, -2, "time");
    lua_pushnumber(L, duration); lua_setfield(L, -2, "duration");
    lua_pushboolean(L, !layer->loop && (layer->speed < 0.0F ? layer->time <= 0.0F : layer->time >= duration)); lua_setfield(L, -2, "finished");
    return 1;
}

bool read_color_field(lua_State* L, int table, const char* key, Float4& color) {
    lua_getfield(L, table, key);
    if (lua_isnil(L, -1)) { lua_pop(L, 1); return false; }
    luaL_checktype(L, -1, LUA_TTABLE);
    std::array<float, 4> v{0.0F, 0.0F, 0.0F, 1.0F};
    for (int i = 0; i < 4; ++i) {
        lua_rawgeti(L, -1, i + 1);
        v[static_cast<std::size_t>(i)] = static_cast<float>(luaL_optnumber(L, -1, v[static_cast<std::size_t>(i)]));
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    color = {v[0], v[1], v[2], v[3]};
    return true;
}

// world.rig_clip_ground(id, clip) -> metres to raise the object so the clip does not dip below the rest pose.
int l_ground_init(lua_State* L) {
    const auto cols = static_cast<std::uint32_t>(std::clamp<lua_Integer>(luaL_checkinteger(L, 1), 2, 512));
    const auto rows = static_cast<std::uint32_t>(std::clamp<lua_Integer>(luaL_checkinteger(L, 2), 2, 512));
    const float sx = static_cast<float>(luaL_checknumber(L, 3));
    const float sz = static_cast<float>(luaL_checknumber(L, 4));
    if (!(sx > 0.0F) || !(sz > 0.0F) || !std::isfinite(sx) || !std::isfinite(sz)) {
        return luaL_error(L, "ground_init: sizeX and sizeZ must be finite positive numbers");
    }
    const std::string_view mat = luaL_optstring(L, 5, "snow");
    GroundMaterial m = GroundMaterial::Snow;
    if (mat == "snow") m = GroundMaterial::Snow;
    else if (mat == "mud") m = GroundMaterial::Mud;
    else if (mat == "sand") m = GroundMaterial::Sand;
    else if (mat == "moss") m = GroundMaterial::Moss;
    else if (mat == "earth") m = GroundMaterial::Earth;
    else return luaL_error(L, "ground_init: material must be 'snow', 'mud', 'sand', 'moss', or 'earth'");
    impl_from_state(L)->deformableGround = std::make_unique<DeformableGround>(cols, rows, sx, sz, 0.0F, 0.0F, m);
    lua_pushboolean(L, 1);
    return 1;
}

int l_ground_stamp_foot(lua_State* L) {
    auto* g = impl_from_state(L)->deformableGround.get();
    if (!g) return luaL_error(L, "ground_stamp_foot: call world.ground_init first");
    g->stamp_footprint(static_cast<float>(luaL_checknumber(L, 1)),
                       static_cast<float>(luaL_checknumber(L, 2)),
                       static_cast<float>(luaL_optnumber(L, 3, 0.0)),
                       static_cast<float>(luaL_optnumber(L, 4, 0.14)),
                       static_cast<float>(luaL_optnumber(L, 5, 0.24)),
                       static_cast<float>(luaL_optnumber(L, 6, 1.0)));
    return 0;
}

int l_ground_stamp_wheel(lua_State* L) {
    auto* g = impl_from_state(L)->deformableGround.get();
    if (!g) return luaL_error(L, "ground_stamp_wheel: call world.ground_init first");
    g->stamp_wheel_segment(static_cast<float>(luaL_checknumber(L, 1)),
                           static_cast<float>(luaL_checknumber(L, 2)),
                           static_cast<float>(luaL_checknumber(L, 3)),
                           static_cast<float>(luaL_checknumber(L, 4)),
                           static_cast<float>(luaL_optnumber(L, 5, 0.28)),
                           static_cast<float>(luaL_optnumber(L, 6, 1.0)));
    return 0;
}

int l_ground_recover(lua_State* L) {
    auto* g = impl_from_state(L)->deformableGround.get();
    if (!g) return 0;
    g->step_recovery(static_cast<float>(luaL_checknumber(L, 1)),
                     static_cast<float>(luaL_optnumber(L, 2, 0.0)));
    return 0;
}

int l_ground_query(lua_State* L) {
    auto* g = impl_from_state(L)->deformableGround.get();
    if (!g) { lua_pushnil(L); return 1; }
    GroundQueryResult q{};
    if (!g->query(static_cast<float>(luaL_checknumber(L, 1)),
                  static_cast<float>(luaL_checknumber(L, 2)), q)) {
        lua_pushnil(L);
        return 1;
    }
    lua_newtable(L);
    lua_pushnumber(L, q.height); lua_setfield(L, -2, "height");
    lua_pushnumber(L, q.normal.x); lua_setfield(L, -2, "nx");
    lua_pushnumber(L, q.normal.y); lua_setfield(L, -2, "ny");
    lua_pushnumber(L, q.normal.z); lua_setfield(L, -2, "nz");
    lua_pushnumber(L, q.rut); lua_setfield(L, -2, "rut");
    lua_pushnumber(L, q.ridge); lua_setfield(L, -2, "ridge");
    lua_pushnumber(L, q.footprint); lua_setfield(L, -2, "footprint");
    lua_pushnumber(L, q.wetness); lua_setfield(L, -2, "wetness");
    lua_pushnumber(L, q.density); lua_setfield(L, -2, "density");
    return 1;
}

int l_carve_init(lua_State* L) {
    const auto sx = static_cast<std::uint32_t>(std::clamp<lua_Integer>(luaL_checkinteger(L, 1), 2, 1024));
    const auto sz = static_cast<std::uint32_t>(std::clamp<lua_Integer>(luaL_checkinteger(L, 2), 2, 1024));
    const float wx = static_cast<float>(luaL_checknumber(L, 3));
    const float wz = static_cast<float>(luaL_checknumber(L, 4));
    const float initialHeight = static_cast<float>(luaL_optnumber(L, 5, 1.0));
    if (!(wx > 0.0F) || !(wz > 0.0F) || !std::isfinite(wx) || !std::isfinite(wz) || !std::isfinite(initialHeight)) {
        return luaL_error(L, "carve_init: worldSizeX, worldSizeZ, and initialHeight must be finite (sizes > 0)");
    }
    impl_from_state(L)->carvingStock = std::make_unique<CarvingStock>(sx, sz, wx, wz, initialHeight);
    return 0;
}

int l_carve_segment(lua_State* L) {
    auto* stock = impl_from_state(L)->carvingStock.get();
    if (!stock) return luaL_error(L, "carve_segment: call world.carve_init first");
    const std::string_view kindStr = luaL_checkstring(L, 1);
    CarvingTool tool{};
    if (kindStr == "flat") tool.kind = CarvingToolKind::FlatEndMill;
    else if (kindStr == "ball") tool.kind = CarvingToolKind::BallEndMill;
    else if (kindStr == "bullnose") tool.kind = CarvingToolKind::BullNoseEndMill;
    else return luaL_error(L, "carve_segment: kind must be 'flat', 'ball', or 'bullnose'");
    tool.radius = static_cast<float>(luaL_checknumber(L, 2));
    const Float3 start{static_cast<float>(luaL_checknumber(L, 3)),
                       static_cast<float>(luaL_checknumber(L, 4)),
                       static_cast<float>(luaL_checknumber(L, 5))};
    const Float3 end{static_cast<float>(luaL_checknumber(L, 6)),
                     static_cast<float>(luaL_checknumber(L, 7)),
                     static_cast<float>(luaL_checknumber(L, 8))};
    tool.cornerRadius = static_cast<float>(luaL_optnumber(L, 9, tool.radius * 0.25F));
    const auto substeps = static_cast<std::uint32_t>(std::clamp<lua_Integer>(luaL_optinteger(L, 10, 16), 1, 4096));
    const double removed = stock->carve_segment(tool, start, end, substeps);
    lua_pushnumber(L, removed);
    return 1;
}

CameraMountKind parse_camera_mount(std::string_view name) noexcept {
    if (name == "tripod") return CameraMountKind::FluidHeadTripod;
    if (name == "locked") return CameraMountKind::LockedTripod;
    if (name == "handheld") return CameraMountKind::HandheldLight;
    if (name == "shoulder") return CameraMountKind::ShoulderRig;
    if (name == "steadicam") return CameraMountKind::Steadicam;
    if (name == "gimbal") return CameraMountKind::GimbalHandheld;
    if (name == "dolly") return CameraMountKind::DollyRails;
    if (name == "crane") return CameraMountKind::Technocrane;
    if (name == "drone") return CameraMountKind::CinemaHeavyDrone;
    return CameraMountKind::ShoulderRig;
}

CinemaLensPreset parse_cinema_lens(std::string_view name) noexcept {
    if (name == "18mm") return CinemaLensPreset::UltraWide18mm;
    if (name == "24mm") return CinemaLensPreset::Wide24mm;
    if (name == "35mm") return CinemaLensPreset::Classic35mm;
    if (name == "50mm") return CinemaLensPreset::Standard50mm;
    if (name == "85mm") return CinemaLensPreset::Portrait85mm;
    if (name == "135mm") return CinemaLensPreset::Telephoto135mm;
    if (name == "anamorphic") return CinemaLensPreset::Anamorphic40mm;
    return CinemaLensPreset::Standard50mm;
}

// std::clamp(NaN, lo, hi) returns NaN, so Wave 5 dials sanitize non-finite input first.
double finite_or(double value, double fallback) noexcept {
    return std::isfinite(value) ? value : fallback;
}
float finite_float(double value, float fallback = 0.0F) noexcept {
    return std::isfinite(value) ? static_cast<float>(value) : fallback;
}
Float3 finite_vec3(double x, double y, double z, Float3 fallback = {}) noexcept {
    return {finite_float(x, fallback.x), finite_float(y, fallback.y), finite_float(z, fallback.z)};
}

int l_camera_rig_init(lua_State* L) {
    const std::string_view mountStr = luaL_optstring(L, 1, "shoulder");
    const std::string_view lensStr = luaL_optstring(L, 2, "35mm");
    const auto seed = static_cast<std::uint32_t>(luaL_optinteger(L, 3, 1337));
    impl_from_state(L)->weightedCameraRig = std::make_unique<WeightedCameraRig>(
        parse_camera_mount(mountStr), parse_cinema_lens(lensStr), seed);
    lua_pushboolean(L, 1);
    return 1;
}

int l_camera_rig_set_mount(lua_State* L) {
    auto* rig = impl_from_state(L)->weightedCameraRig.get();
    if (!rig) return luaL_error(L, "camera_rig_set_mount: call world.camera_rig_init first");
    const std::string_view mountStr = luaL_checkstring(L, 1);
    const float handoff = static_cast<float>(std::max(0.0, finite_or(luaL_optnumber(L, 2, 0.75), 0.75)));
    rig->set_mount(parse_camera_mount(mountStr), handoff);
    return 0;
}

int l_camera_rig_update(lua_State* L) {
    auto* rig = impl_from_state(L)->weightedCameraRig.get();
    if (!rig) return luaL_error(L, "camera_rig_update: call world.camera_rig_init first");
    const float dt = static_cast<float>(std::clamp(finite_or(luaL_checknumber(L, 1), 1.0 / 60.0), 1.0e-5, 0.25));
    const Float3 pos = finite_vec3(luaL_checknumber(L, 2), luaL_checknumber(L, 3), luaL_checknumber(L, 4));
    const Float3 look = finite_vec3(luaL_checknumber(L, 5), luaL_checknumber(L, 6), luaL_checknumber(L, 7));
    const float roll = finite_float(luaL_optnumber(L, 8, 0.0));
    const CameraRigFrame f = rig->update(dt, pos, look, roll);
    lua_newtable(L);
    lua_pushnumber(L, f.position.x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, f.position.y); lua_setfield(L, -2, "y");
    lua_pushnumber(L, f.position.z); lua_setfield(L, -2, "z");
    lua_pushnumber(L, f.lookAt.x); lua_setfield(L, -2, "lx");
    lua_pushnumber(L, f.lookAt.y); lua_setfield(L, -2, "ly");
    lua_pushnumber(L, f.lookAt.z); lua_setfield(L, -2, "lz");
    lua_pushnumber(L, f.rollRadians); lua_setfield(L, -2, "roll");
    lua_pushnumber(L, f.verticalFovRadians); lua_setfield(L, -2, "fov");
    lua_pushnumber(L, f.focalLengthMm); lua_setfield(L, -2, "focal_mm");
    lua_pushnumber(L, f.linearSpeedMetersPerSec); lua_setfield(L, -2, "speed");
    return 1;
}

int l_fireworks_launch(lua_State* L) {
    auto* impl = impl_from_state(L);
    if (!impl->fireworks) impl->fireworks = std::make_unique<FireworksEffectSystem>(4242U);
    const Float3 origin = finite_vec3(luaL_checknumber(L, 1), luaL_checknumber(L, 2), luaL_checknumber(L, 3));
    const Float3 vel = finite_vec3(luaL_optnumber(L, 4, 0.0), luaL_optnumber(L, 5, 7.5),
                                   luaL_optnumber(L, 6, 0.0), {0.0F, 7.5F, 0.0F});
    const Float3 col = finite_vec3(luaL_optnumber(L, 7, 1.0), luaL_optnumber(L, 8, 0.72),
                                   luaL_optnumber(L, 9, 0.25), {1.0F, 0.72F, 0.25F});
    const float fuse = static_cast<float>(std::clamp(finite_or(luaL_optnumber(L, 10, 0.8), 0.8), 0.05, 5.0));
    const std::string_view styleStr = luaL_optstring(L, 11, "peony");
    FireworkBurstStyle style = FireworkBurstStyle::PeonySphere;
    if (styleStr == "willow") style = FireworkBurstStyle::WillowTrails;
    else if (styleStr == "ring") style = FireworkBurstStyle::RingHalo;
    else if (styleStr == "crackle") style = FireworkBurstStyle::DoubleCrackle;
    impl->fireworks->launch_shell(origin, vel, col, fuse, style);
    lua_pushinteger(L, static_cast<lua_Integer>(impl->fireworks->particles().size()));
    return 1;
}

int l_fireworks_step(lua_State* L) {
    auto* impl = impl_from_state(L);
    if (!impl->fireworks) impl->fireworks = std::make_unique<FireworksEffectSystem>(4242U);
    const float dt = static_cast<float>(std::clamp(finite_or(luaL_checknumber(L, 1), 1.0 / 60.0), 1.0e-5, 0.25));
    impl->fireworks->step(dt);
    lua_newtable(L);
    lua_pushinteger(L, static_cast<lua_Integer>(impl->fireworks->particles().size()));
    lua_setfield(L, -2, "particles");
    lua_pushinteger(L, static_cast<lua_Integer>(impl->fireworks->active_lights().size()));
    lua_setfield(L, -2, "lights");
    return 1;
}

int l_cloth_init(lua_State* L) {
    const auto cols = static_cast<std::uint32_t>(std::clamp<lua_Integer>(luaL_optinteger(L, 1, 8), 2, 48));
    const auto rows = static_cast<std::uint32_t>(std::clamp<lua_Integer>(luaL_optinteger(L, 2, 8), 2, 48));
    const float w = static_cast<float>(std::clamp(finite_or(luaL_optnumber(L, 3, 1.4), 1.4), 0.1, 20.0));
    const float h = static_cast<float>(std::clamp(finite_or(luaL_optnumber(L, 4, 1.8), 1.8), 0.1, 20.0));
    const Float3 origin = finite_vec3(luaL_optnumber(L, 5, 0.0), luaL_optnumber(L, 6, 2.2),
                                      luaL_optnumber(L, 7, -1.0), {0.0F, 2.2F, -1.0F});
    const std::string_view fabricStr = luaL_optstring(L, 8, "silk");
    ClothFabricPreset fabric = ClothFabricPreset::Silk;
    if (fabricStr == "cotton") fabric = ClothFabricPreset::Cotton;
    else if (fabricStr == "denim") fabric = ClothFabricPreset::Denim;
    else if (fabricStr == "canvas") fabric = ClothFabricPreset::Canvas;
    else if (fabricStr == "leather") fabric = ClothFabricPreset::Leather;
    else if (fabricStr == "wool") fabric = ClothFabricPreset::Wool;
    else if (fabricStr == "nylon") fabric = ClothFabricPreset::Nylon;
    auto cloth = std::make_unique<XpbdClothMesh>(XpbdClothMesh::make_grid(cols, rows, w, h, origin, fabric));
    cloth->set_vertex_hold(0U, -1.0F, origin);
    cloth->set_vertex_hold(cols - 1U, -1.0F, {origin.x + w, origin.y, origin.z});
    impl_from_state(L)->xpbdCloth = std::move(cloth);
    lua_pushinteger(L, static_cast<lua_Integer>(cols * rows));
    return 1;
}

int l_cloth_step(lua_State* L) {
    auto* cloth = impl_from_state(L)->xpbdCloth.get();
    if (!cloth) return luaL_error(L, "cloth_step: call world.cloth_init first");
    const float dt = static_cast<float>(std::clamp(finite_or(luaL_checknumber(L, 1), 1.0 / 60.0), 1.0e-5, 0.1));
    const Float3 wind = finite_vec3(luaL_optnumber(L, 2, 1.2), luaL_optnumber(L, 3, 0.0),
                                    luaL_optnumber(L, 4, 0.6), {1.2F, 0.0F, 0.6F});
    const float groundY = finite_float(luaL_optnumber(L, 5, 0.0));
    const ClothStepStats stats = cloth->step(dt, {0.0F, -9.81F, 0.0F}, wind, {}, groundY, 3U);
    lua_newtable(L);
    lua_pushinteger(L, static_cast<lua_Integer>(cloth->positions().size())); lua_setfield(L, -2, "vertices");
    lua_pushinteger(L, static_cast<lua_Integer>(stats.activeEdges)); lua_setfield(L, -2, "active_edges");
    lua_pushinteger(L, static_cast<lua_Integer>(stats.tornEdgesThisStep)); lua_setfield(L, -2, "torn_this_step");
    lua_pushinteger(L, static_cast<lua_Integer>(stats.totalTornEdges)); lua_setfield(L, -2, "total_torn");
    lua_pushnumber(L, stats.maxStrain); lua_setfield(L, -2, "max_strain");
    return 1;
}

int l_carve_height(lua_State* L) {
    const auto* stock = impl_from_state(L)->carvingStock.get();
    if (!stock) { lua_pushnil(L); return 1; }
    const lua_Integer ix = luaL_checkinteger(L, 1);
    const lua_Integer iz = luaL_checkinteger(L, 2);
    if (ix < 0 || iz < 0 || ix >= static_cast<lua_Integer>(stock->size_x()) ||
        iz >= static_cast<lua_Integer>(stock->size_z())) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushnumber(L, stock->height_at(static_cast<std::uint32_t>(ix), static_cast<std::uint32_t>(iz)));
    return 1;
}

int l_carve_volume(lua_State* L) {
    const auto* stock = impl_from_state(L)->carvingStock.get();
    lua_pushnumber(L, stock ? stock->removed_volume() : 0.0);
    return 1;
}

int l_rig_clip_ground(lua_State* L) {
    RigInstance* rig = rig_argument(L);
    const char* clip = luaL_checkstring(L, 2);
    if (!rig) return rig_failed(L, "the object has no rig");
    const auto ground = rig->clip_ground(clip);
    if (!ground) return rig_failed(L, std::string("the model has no clip '") + clip + "'");
    lua_pushnumber(L, *ground);
    return 1;
}

int l_rig_material(lua_State* L) {
    RigInstance* rig = rig_argument(L);
    const char* material = luaL_checkstring(L, 2);
    luaL_checktype(L, 3, LUA_TTABLE);
    RigMaterialOverride change;
    Float4 color{};
    if (read_color_field(L, 3, "base_color", color)) change.baseColor = color;
    if (read_color_field(L, 3, "emissive", color)) change.emissive = Float3{color.x, color.y, color.z};
    if (read_color_field(L, 3, "text_color", color)) change.textColor = {color.x, color.y, color.z};
    lua_getfield(L, 3, "text");
    if (!lua_isnil(L, -1)) change.text = luaL_checkstring(L, -1);
    lua_pop(L, 1);
    if (!rig) return rig_failed(L, "the object has no rig");
    if (!rig->set_material(material, change)) return rig_failed(L, std::string("the rig has no material '") + material + "', or a value is out of range");
    lua_pushboolean(L, 1);
    return 1;
}

int l_rig_show(lua_State* L) {
    RigInstance* rig = rig_argument(L);
    const char* part = luaL_checkstring(L, 2);
    const bool visible = lua_toboolean(L, 3) != 0;
    if (!rig) return rig_failed(L, "the object has no rig");
    if (!rig->set_part_visible(part, visible)) return rig_failed(L, std::string("the rig has no part '") + part + "'");
    lua_pushboolean(L, 1);
    return 1;
}

int l_sphere_overlap(lua_State* L) {
    const Float3 center = check_float3(L, 1);
    const float radius = static_cast<float>(luaL_checknumber(L, 4));
    const auto ids = world_from_state(L).sphere_overlap(center, radius);
    lua_newtable(L);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        lua_pushinteger(L, static_cast<lua_Integer>(ids[i]));
        lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    return 1;
}

int l_is_action_pressed(lua_State* L) {
    lua_pushboolean(L, world_from_state(L).is_action_pressed(luaL_checkstring(L, 1)));
    return 1;
}

int l_set_action_pressed(lua_State* L) {
    world_from_state(L).set_action_pressed(luaL_checkstring(L, 1), lua_toboolean(L, 2) != 0);
    return 0;
}

int l_get_axis(lua_State* L) {
    lua_pushnumber(L, world_from_state(L).get_axis(luaL_checkstring(L, 1)));
    return 1;
}

int l_set_axis(lua_State* L) {
    world_from_state(L).set_axis(luaL_checkstring(L, 1), static_cast<float>(luaL_checknumber(L, 2)));
    return 0;
}

int l_spawn_box(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const auto sizeVoxels = static_cast<int>(luaL_checkinteger(L, 2));
    const float voxelSizeMeters = static_cast<float>(luaL_checknumber(L, 3));
    const Float3 position = check_float3(L, 4);
    const bool dynamic = lua_toboolean(L, 7) != 0;
    const double density = luaL_optnumber(L, 8, 1000.0);
    if (sizeVoxels <= 0 || sizeVoxels > 64) return luaL_error(L, "sizeVoxels must be between 1 and 64");
    if (!(voxelSizeMeters > 0.0F)) return luaL_error(L, "voxelSizeMeters must be positive");

    GameObjectDesc desc;
    desc.name = name;
    desc.voxelSizeMeters = voxelSizeMeters;
    desc.transform = make_rigid_transform(position, {});
    desc.dynamic = dynamic;
    desc.densityKilogramsPerCubicMeter = density;
    auto voxels = std::make_unique<VoxelObject>(1);
    for (int x = 0; x < sizeVoxels; ++x)
        for (int y = 0; y < sizeVoxels; ++y)
            for (int z = 0; z < sizeVoxels; ++z) voxels->set_voxel({x, y, z}, 1);
    desc.voxels = std::move(voxels);

    std::string error;
    const GameObjectId id = world_from_state(L).create_object(std::move(desc), &error);
    if (id == kInvalidGameObjectId) {
        lua_pushnil(L);
        lua_pushstring(L, error.c_str());
        return 2;
    }
    lua_pushinteger(L, static_cast<lua_Integer>(id));
    return 1;
}

// A non-cube variant, added specifically because world.spawn_box's cube-only shape is an easy
// mistake to make for the extremely common case of a floor/wall/platform: sizing it wide
// enough horizontally under spawn_box's single-size parameter makes it that many voxels *tall*
// too, tall enough to bury whatever gets dropped onto it (this bit two different test files
// independently while building this feature; see docs/scripting_implementation_notes.md).
int l_spawn_box3(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const auto sizeX = static_cast<int>(luaL_checkinteger(L, 2));
    const auto sizeY = static_cast<int>(luaL_checkinteger(L, 3));
    const auto sizeZ = static_cast<int>(luaL_checkinteger(L, 4));
    const float voxelSizeMeters = static_cast<float>(luaL_checknumber(L, 5));
    const Float3 position = check_float3(L, 6);
    const bool dynamic = lua_toboolean(L, 9) != 0;
    const double density = luaL_optnumber(L, 10, 1000.0);
    if (sizeX <= 0 || sizeX > 128 || sizeY <= 0 || sizeY > 128 || sizeZ <= 0 || sizeZ > 128)
        return luaL_error(L, "sizeX/sizeY/sizeZ must each be between 1 and 128");
    if (!(voxelSizeMeters > 0.0F)) return luaL_error(L, "voxelSizeMeters must be positive");

    GameObjectDesc desc;
    desc.name = name;
    desc.voxelSizeMeters = voxelSizeMeters;
    desc.transform = make_rigid_transform(position, {});
    desc.dynamic = dynamic;
    desc.densityKilogramsPerCubicMeter = density;
    auto voxels = std::make_unique<VoxelObject>(1);
    for (int x = 0; x < sizeX; ++x)
        for (int y = 0; y < sizeY; ++y)
            for (int z = 0; z < sizeZ; ++z) voxels->set_voxel({x, y, z}, 1);
    desc.voxels = std::move(voxels);

    std::string error;
    const GameObjectId id = world_from_state(L).create_object(std::move(desc), &error);
    if (id == kInvalidGameObjectId) {
        lua_pushnil(L);
        lua_pushstring(L, error.c_str());
        return 2;
    }
    lua_pushinteger(L, static_cast<lua_Integer>(id));
    return 1;
}

int l_destroy(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, world_from_state(L).destroy_object(id));
    return 1;
}

int l_pool_create_box(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const auto capacity = static_cast<std::size_t>(luaL_checkinteger(L, 2));
    const auto sizeX = static_cast<int>(luaL_checkinteger(L, 3));
    const auto sizeY = static_cast<int>(luaL_checkinteger(L, 4));
    const auto sizeZ = static_cast<int>(luaL_checkinteger(L, 5));
    const float voxelSizeMeters = static_cast<float>(luaL_checknumber(L, 6));
    const bool dynamic = lua_toboolean(L, 7) != 0;
    const double density = luaL_optnumber(L, 8, 1000.0);
    if (capacity == 0U || capacity > 65536U) return luaL_error(L, "capacity must be between 1 and 65536");
    if (sizeX <= 0 || sizeX > 128 || sizeY <= 0 || sizeY > 128 || sizeZ <= 0 || sizeZ > 128)
        return luaL_error(L, "sizeX/sizeY/sizeZ must each be between 1 and 128");
    if (!(voxelSizeMeters > 0.0F)) return luaL_error(L, "voxelSizeMeters must be positive");

    GameObjectPoolDesc pool;
    pool.name = name;
    pool.capacity = capacity;
    pool.prototype.name = std::string(name) + " pooled object";
    pool.prototype.voxelSizeMeters = voxelSizeMeters;
    pool.prototype.dynamic = dynamic;
    pool.prototype.densityKilogramsPerCubicMeter = density;
    pool.prototype.voxels = std::make_unique<VoxelObject>(1);
    for (int x = 0; x < sizeX; ++x)
        for (int y = 0; y < sizeY; ++y)
            for (int z = 0; z < sizeZ; ++z) pool.prototype.voxels->set_voxel({x, y, z}, 1);
    std::string error;
    const GameObjectPoolId poolId = world_from_state(L).register_pool(std::move(pool), &error);
    if (poolId == kInvalidGameObjectPoolId) {
        lua_pushnil(L); lua_pushlstring(L, error.data(), error.size()); return 2;
    }
    lua_pushinteger(L, static_cast<lua_Integer>(poolId));
    return 1;
}

int l_pool_acquire(lua_State* L) {
    const auto poolId = static_cast<GameObjectPoolId>(luaL_checkinteger(L, 1));
    const Float3 position = check_float3(L, 2);
    std::string error;
    const GameObjectId id = world_from_state(L).acquire_from_pool(
        poolId, make_rigid_transform(position, {}), &error);
    if (id == kInvalidGameObjectId) {
        lua_pushnil(L); lua_pushlstring(L, error.data(), error.size()); return 2;
    }
    lua_pushinteger(L, static_cast<lua_Integer>(id));
    return 1;
}

int l_pool_release(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    std::string error;
    const bool success = world_from_state(L).release_to_pool(id, &error);
    lua_pushboolean(L, success);
    if (!success) { lua_pushlstring(L, error.data(), error.size()); return 2; }
    return 1;
}

int l_pool_available(lua_State* L) {
    const auto poolId = static_cast<GameObjectPoolId>(luaL_checkinteger(L, 1));
    lua_pushinteger(L, static_cast<lua_Integer>(world_from_state(L).pool_available(poolId)));
    return 1;
}

// "rock.graph?as=polygon&node=wall&dial.age=0.8": made on the spot, see dve/solid_graph_asset.hpp
GameObjectId spawn_solid_graph(
    GameWorld& world, const ContentSource* content, std::string_view text, Float3 position, bool dynamic,
    bool structural, std::string& error) {
    const auto source = parse_solid_graph_source(text, &error);
    if (!source) return kInvalidGameObjectId;
    std::vector<std::byte> bytes;
    if (content != nullptr) {
        ContentError readError;
        auto read = content->read(source->path, &readError, kMaximumSolidGraphTextBytes);
        if (!read) {
            error = readError.message.empty() ? "could not read " + source->path : readError.message;
            return kInvalidGameObjectId;
        }
        bytes = std::move(*read);
    } else {
        std::ifstream file(source->path, std::ios::binary);
        const std::string data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        if (data.empty()) {
            error = "could not read " + source->path;
            return kInvalidGameObjectId;
        }
        const auto view = std::as_bytes(std::span(data.data(), data.size()));
        bytes.assign(view.begin(), view.end());
    }
    SolidGraphCookResult cooked = cook_solid_graph(
        {reinterpret_cast<const char*>(bytes.data()), bytes.size()}, source->use, source->output, source->objectId);
    if (!cooked) {
        error = cooked.error;
        return kInvalidGameObjectId;
    }
    const std::string name = std::filesystem::path(source->path).stem().string();
    const RigidTransform transform = make_rigid_transform(position, {});
    const GameObjectId id = cooked.voxels
        ? world.spawn_cooked_asset(std::move(*cooked.voxels), name, transform, dynamic, structural, &error)
        : world.spawn_cooked_polygon_asset(std::move(*cooked.polygons), name, transform, dynamic, structural, &error);
    if (id != kInvalidGameObjectId)
        (void)world.set_object_source(id, GameObjectSource{format_solid_graph_source(*source), solid_graph_content_hash(bytes), false});
    return id;
}

// The fifth argument is true for a thing that falls, or {solid = false} for one that only shows and may be moved freely.
int l_spawn_asset(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    const Float3 position = check_float3(L, 2);
    bool dynamic = false, structural = lua_isnoneornil(L, 6) || lua_toboolean(L, 6) != 0, solid = true;
    if (lua_istable(L, 5)) {
        const auto flag = [L](const char* name, bool otherwise) { lua_getfield(L, 5, name); const bool v = lua_isnil(L, -1) ? otherwise : lua_toboolean(L, -1) != 0; lua_pop(L, 1); return v; };
        solid = flag("solid", true); dynamic = flag("dynamic", false); structural = flag("structural", true);
    } else dynamic = lua_toboolean(L, 5) != 0;
    std::string error;
    GameObjectId id = kInvalidGameObjectId;
    if (is_solid_graph_source(path)) {
        id = spawn_solid_graph(world_from_state(L), impl_from_state(L)->content, path, position, dynamic, structural, error);
    } else if (const ContentSource* content = impl_from_state(L)->content) {
        ContentError readError;
        const auto bytes = content->read(path, &readError);
        if (!bytes) {
            error = readError.message.empty() ? std::string("could not read ") + path : readError.message;
        } else {
            const std::filesystem::path asPath(path);
            id = world_from_state(L).spawn_asset_from_bytes(
                *bytes, asPath.extension().string(), asPath.stem().string(),
                make_rigid_transform(position, {}), dynamic, structural, &error, !solid);
            // Lets a save game store this object's voxels as a delta against the asset.
            if (id != kInvalidGameObjectId)
                (void)world_from_state(L).set_object_source(id, GameObjectSource{path, game_save_content_hash(*bytes), false});
        }
    } else {
        id = world_from_state(L).spawn_asset(
            path, "", make_rigid_transform(position, {}), dynamic, structural, &error);
        if (id != kInvalidGameObjectId) {
            std::ifstream file(path, std::ios::binary);
            const std::string data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            if (file.good() || file.eof())
                (void)world_from_state(L).set_object_source(
                    id, GameObjectSource{path, game_save_content_hash(std::as_bytes(std::span(data.data(), data.size()))), false});
        }
    }
    if (id == kInvalidGameObjectId) {
        lua_pushnil(L);
        lua_pushstring(L, error.c_str());
        return 2;
    }
    lua_pushinteger(L, static_cast<lua_Integer>(id));
    return 1;
}

int l_schedule_once(lua_State* L) {
    const float seconds = static_cast<float>(luaL_checknumber(L, 1));
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_pushvalue(L, 2);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    const auto id = world_from_state(L).schedule_once(seconds, [L, ref]() {
        lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
        if (lua_pcall(L, 0, 0, 0) != LUA_OK) report_callback_error(L, "timer");
        luaL_unref(L, LUA_REGISTRYINDEX, ref); // one-shot: never fires again, safe to release now
    });
    lua_pushinteger(L, static_cast<lua_Integer>(id));
    return 1;
}

int l_schedule_repeating(lua_State* L) {
    const float interval = static_cast<float>(luaL_checknumber(L, 1));
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_pushvalue(L, 2);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    const auto id = world_from_state(L).schedule_repeating(interval, [L, ref]() {
        lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
        if (lua_pcall(L, 0, 0, 0) != LUA_OK) report_callback_error(L, "timer");
    });
    lua_pushinteger(L, static_cast<lua_Integer>(id));
    return 1;
}

void release_named_timer(lua_State* L, GameScriptHost::Impl* impl, std::uint64_t id) {
    const auto it = impl->namedTimers.find(id);
    if (it == impl->namedTimers.end()) return;
    if (it->second.dataRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, it->second.dataRef);
    impl->namedTimers.erase(it);
}

// The callback a named timer runs: resolves handler and payload by timer id at fire time, so
// a timer restored from a save (bound again by load_state) behaves like the original.
std::function<void()> named_timer_callback(lua_State* L, GameScriptHost::Impl* impl, std::uint64_t id) {
    return [L, impl, id]() {
        const auto it = impl->namedTimers.find(id);
        if (it == impl->namedTimers.end()) return;
        const auto handler = impl->timerHandlers.find(it->second.handler);
        const bool repeating = it->second.repeating;
        if (handler != impl->timerHandlers.end()) {
            lua_rawgeti(L, LUA_REGISTRYINDEX, handler->second);
            if (it->second.dataRef != LUA_NOREF) lua_rawgeti(L, LUA_REGISTRYINDEX, it->second.dataRef);
            else lua_pushnil(L);
            lua_pushinteger(L, static_cast<lua_Integer>(id));
            if (lua_pcall(L, 2, 0, 0) != LUA_OK) report_callback_error(L, "named timer");
        } else if (impl->logSink) {
            impl->logSink(true, "named timer handler '" + it->second.handler + "' is not registered");
        }
        if (!repeating) release_named_timer(L, impl, id);
    };
}

int l_timer_handler(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_pushvalue(L, 2);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    GameScriptHost::Impl* impl = impl_from_state(L);
    if (const auto it = impl->timerHandlers.find(std::string_view(name)); it != impl->timerHandlers.end()) {
        luaL_unref(L, LUA_REGISTRYINDEX, it->second);
        it->second = ref;
    } else {
        impl->timerHandlers.emplace(name, ref);
    }
    return 0;
}

int schedule_named(lua_State* L, bool repeating) {
    const float seconds = static_cast<float>(luaL_checknumber(L, 1));
    const char* name = luaL_checkstring(L, 2);
    GameScriptHost::Impl* impl = impl_from_state(L);
    if (!impl->timerHandlers.contains(std::string_view(name)))
        return luaL_error(L, "no world.timer_handler('%s', fn) is registered", name);
    int dataRef = LUA_NOREF;
    if (!lua_isnoneornil(L, 3)) {
        lua_pushvalue(L, 3);
        dataRef = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    GameWorld& world = *impl->world;
    // The id is known only after scheduling, so the callback reads it from a shared cell.
    auto cell = std::make_shared<std::uint64_t>(0U);
    auto callback = [L, impl, cell]() { named_timer_callback(L, impl, *cell)(); };
    const GameWorld::TimerId id = repeating ? world.schedule_repeating(seconds, callback)
                                            : world.schedule_once(seconds, callback);
    *cell = id;
    impl->namedTimers[id] = {name, dataRef, repeating};
    lua_pushinteger(L, static_cast<lua_Integer>(id));
    return 1;
}

int l_schedule_once_named(lua_State* L) { return schedule_named(L, false); }
int l_schedule_repeating_named(lua_State* L) { return schedule_named(L, true); }

int l_cancel_timer(lua_State* L) {
    const auto id = static_cast<GameWorld::TimerId>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, world_from_state(L).cancel_timer(id));
    release_named_timer(L, impl_from_state(L), id);
    return 1;
}

int l_on_tick(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    lua_pushvalue(L, 1);
    impl_from_state(L)->tickRefs.push_back(luaL_ref(L, LUA_REGISTRYINDEX));
    return 0;
}

int l_on_damage(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    lua_pushvalue(L, 1);
    impl_from_state(L)->damageRefs.push_back(luaL_ref(L, LUA_REGISTRYINDEX));
    return 0;
}

int l_on_destroyed(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    lua_pushvalue(L, 1);
    impl_from_state(L)->destroyRefs.push_back(luaL_ref(L, LUA_REGISTRYINDEX));
    return 0;
}

int l_on_lifecycle(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    lua_pushvalue(L, 1);
    impl_from_state(L)->lifecycleRefs.push_back(luaL_ref(L, LUA_REGISTRYINDEX));
    return 0;
}


CharacterControllerConfig check_character_config(lua_State* L, int index) {
    CharacterControllerConfig config;
    if (lua_isnoneornil(L, index)) return config;
    luaL_checktype(L, index, LUA_TTABLE);
    const auto read_number = [&](const char* name, float& target) {
        lua_getfield(L, index, name);
        if (!lua_isnil(L, -1)) target = static_cast<float>(luaL_checknumber(L, -1));
        lua_pop(L, 1);
    };
    const auto read_integer = [&](const char* name, std::uint32_t& target) {
        lua_getfield(L, index, name);
        if (!lua_isnil(L, -1)) target = static_cast<std::uint32_t>(luaL_checkinteger(L, -1));
        lua_pop(L, 1);
    };
    read_number("standing_height", config.standingHeightMeters);
    read_number("crouched_height", config.crouchedHeightMeters);
    read_number("radius", config.radiusMeters);
    read_number("skin", config.skinMeters);
    read_number("speed", config.maximumGroundSpeedMetersPerSecond);
    read_number("ground_acceleration", config.groundAccelerationMetersPerSecondSquared);
    read_number("air_acceleration", config.airAccelerationMetersPerSecondSquared);
    read_number("braking", config.groundBrakingMetersPerSecondSquared);
    read_number("gravity", config.gravityMetersPerSecondSquared);
    read_number("jump_speed", config.jumpSpeedMetersPerSecond);
    read_number("maximum_fall_speed", config.maximumFallSpeedMetersPerSecond);
    read_number("maximum_slope_degrees", config.maximumSlopeDegrees);
    read_number("step_height", config.stepHeightMeters);
    read_number("ground_probe", config.groundProbeMeters);
    read_number("coyote_time", config.coyoteTimeSeconds);
    read_number("jump_buffer", config.jumpBufferSeconds);
    read_integer("slide_iterations", config.maximumSlideIterations);
    return config;
}

int l_character_add(lua_State* L) {
    const auto pawn = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const CharacterControllerConfig config = check_character_config(L, 2);
    std::string error;
    const bool success = world_from_state(L).gameplay().add_character(pawn, config, &error);
    lua_pushboolean(L, success);
    if (!success) { lua_pushstring(L, error.c_str()); return 2; }
    return 1;
}

int l_character_remove(lua_State* L) {
    lua_pushboolean(L, world_from_state(L).gameplay().remove_character(
        static_cast<GameObjectId>(luaL_checkinteger(L, 1))));
    return 1;
}

int l_character_set_input(lua_State* L) {
    const auto pawn = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    CharacterInput input;
    input.move = {static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)), 0.0F};
    input.jumpPressed = lua_toboolean(L, 4) != 0;
    input.crouchHeld = lua_toboolean(L, 5) != 0;
    lua_pushboolean(L, world_from_state(L).gameplay().set_character_input(pawn, input));
    return 1;
}

int l_character_get(lua_State* L) {
    const auto pawn = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const auto* state = world_from_state(L).gameplay().character(pawn);
    if (!state) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    lua_pushinteger(L, static_cast<lua_Integer>(state->pawn)); lua_setfield(L, -2, "pawn");
    push_float3_table(L, state->velocity); lua_setfield(L, -2, "velocity");
    lua_pushboolean(L, state->grounded); lua_setfield(L, -2, "grounded");
    lua_pushinteger(L, static_cast<lua_Integer>(state->supportObject)); lua_setfield(L, -2, "support");
    push_float3_table(L, state->groundNormal); lua_setfield(L, -2, "ground_normal");
    lua_pushstring(L, state->stance == CharacterStance::Standing ? "standing" : "crouched");
    lua_setfield(L, -2, "stance");
    lua_pushinteger(L, static_cast<lua_Integer>(state->fixedTick)); lua_setfield(L, -2, "fixed_tick");
    return 1;
}

int l_player_create(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const bool local = lua_isnoneornil(L, 2) ? true : lua_toboolean(L, 2) != 0;
    lua_pushinteger(L, static_cast<lua_Integer>(world_from_state(L).gameplay().create_player(name, local)));
    return 1;
}

int l_player_destroy(lua_State* L) {
    lua_pushboolean(L, world_from_state(L).gameplay().destroy_player(
        static_cast<GamePlayerId>(luaL_checkinteger(L, 1))));
    return 1;
}

int l_player_possess(lua_State* L) {
    const auto player = static_cast<GamePlayerId>(luaL_checkinteger(L, 1));
    const auto pawn = static_cast<GameObjectId>(luaL_checkinteger(L, 2));
    std::string error;
    const bool success = world_from_state(L).gameplay().possess(player, pawn, &error);
    lua_pushboolean(L, success);
    if (!success) { lua_pushstring(L, error.c_str()); return 2; }
    return 1;
}

int l_player_unpossess(lua_State* L) {
    lua_pushboolean(L, world_from_state(L).gameplay().unpossess(
        static_cast<GamePlayerId>(luaL_checkinteger(L, 1))));
    return 1;
}

int l_player_set_input(lua_State* L) {
    const auto player = static_cast<GamePlayerId>(luaL_checkinteger(L, 1));
    CharacterInput input;
    input.move = {static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)), 0.0F};
    input.jumpPressed = lua_toboolean(L, 4) != 0;
    input.crouchHeld = lua_toboolean(L, 5) != 0;
    lua_pushboolean(L, world_from_state(L).gameplay().set_player_input(player, input));
    return 1;
}

int l_trigger_create_box(lua_State* L) {
    TriggerVolumeDesc desc;
    desc.name = luaL_checkstring(L, 1);
    desc.shape = TriggerShape::Box;
    desc.transform.position = check_float3(L, 2);
    desc.halfExtents = check_float3(L, 5);
    desc.oneShot = lua_toboolean(L, 8) != 0;
    if (!lua_isnoneornil(L, 9)) desc.requiredTag = luaL_checkstring(L, 9);
    std::string error;
    const GameTriggerId id = world_from_state(L).gameplay().create_trigger(std::move(desc), &error);
    if (id == kInvalidGameTriggerId) { lua_pushnil(L); lua_pushstring(L, error.c_str()); return 2; }
    lua_pushinteger(L, static_cast<lua_Integer>(id)); return 1;
}

int l_trigger_create_sphere(lua_State* L) {
    TriggerVolumeDesc desc;
    desc.name = luaL_checkstring(L, 1);
    desc.shape = TriggerShape::Sphere;
    desc.transform.position = check_float3(L, 2);
    desc.radiusMeters = static_cast<float>(luaL_checknumber(L, 5));
    desc.oneShot = lua_toboolean(L, 6) != 0;
    if (!lua_isnoneornil(L, 7)) desc.requiredTag = luaL_checkstring(L, 7);
    std::string error;
    const GameTriggerId id = world_from_state(L).gameplay().create_trigger(std::move(desc), &error);
    if (id == kInvalidGameTriggerId) { lua_pushnil(L); lua_pushstring(L, error.c_str()); return 2; }
    lua_pushinteger(L, static_cast<lua_Integer>(id)); return 1;
}

int l_trigger_set_enabled(lua_State* L) {
    lua_pushboolean(L, world_from_state(L).gameplay().set_trigger_enabled(
        static_cast<GameTriggerId>(luaL_checkinteger(L, 1)), lua_toboolean(L, 2) != 0));
    return 1;
}

int l_trigger_fired(lua_State* L) {
    lua_pushboolean(L, world_from_state(L).gameplay().trigger_fired(
        static_cast<GameTriggerId>(luaL_checkinteger(L, 1))));
    return 1;
}

int l_on_trigger(lua_State* L) {
    luaL_checktype(L, 1, LUA_TFUNCTION);
    lua_pushvalue(L, 1);
    impl_from_state(L)->triggerRefs.push_back(luaL_ref(L, LUA_REGISTRYINDEX));
    return 0;
}

int l_log(lua_State* L) {
    const char* message = luaL_checkstring(L, 1);
    GameScriptHost::Impl* impl = impl_from_state(L);
    if (impl && impl->logSink) impl->logSink(false, message);
    else std::printf("[lua] %s\n", message);
    return 0;
}

int l_set_global(lua_State* L) {
    const char* key = luaL_checkstring(L, 1);
    const double value = luaL_checknumber(L, 2);
    GameScriptHost::Impl* impl = impl_from_state(L);
    std::string error;
    const bool feedsMaterials = impl->materials.parameter_collection().scalar_slot(key).has_value() ||
                                impl->materials.uses_global_scalar(key);
    if (feedsMaterials && !impl->materials.set_global_scalar(key, static_cast<float>(value), &error)) {
        lua_pushboolean(L, 0);
        lua_pushstring(L, error.c_str());
        return 2;
    }
    // Ordinary gameplay globals remain an unbounded script dictionary. Only canonical MPC
    // names or names explicitly bound by a master consume one of the fixed GPU slots.
    impl->globals[key] = value;
    lua_pushboolean(L, 1);
    return 1;
}

int l_get_global(lua_State* L) {
    const char* key = luaL_checkstring(L, 1);
    GameScriptHost::Impl* impl = impl_from_state(L);
    const auto it = impl->globals.find(key);
    if (it != impl->globals.end()) { lua_pushnumber(L, it->second); return 1; }
    if (const auto materialGlobal = impl->materials.parameter_collection().scalar(key)) {
        lua_pushnumber(L, *materialGlobal);
        return 1;
    }
    lua_pushnil(L);
    return 1;
}


int l_set_global_vector(lua_State* L) {
    const char* key = luaL_checkstring(L, 1);
    Float4 value{
        static_cast<float>(luaL_checknumber(L, 2)),
        static_cast<float>(luaL_checknumber(L, 3)),
        static_cast<float>(luaL_checknumber(L, 4)),
        static_cast<float>(luaL_optnumber(L, 5, 1.0))};
    GameScriptHost::Impl* impl = impl_from_state(L);
    std::string error;
    if (!impl->materials.set_global_vector(key, value, &error)) {
        lua_pushboolean(L, 0);
        lua_pushstring(L, error.c_str());
        return 2;
    }
    impl->globalVectors[key] = value;
    lua_pushboolean(L, 1);
    return 1;
}

int l_get_global_vector(lua_State* L) {
    const char* key = luaL_checkstring(L, 1);
    GameScriptHost::Impl* impl = impl_from_state(L);
    const auto it = impl->globalVectors.find(key);
    if (it != impl->globalVectors.end()) { push_float4_table(L, it->second); return 1; }
    if (const auto materialGlobal = impl->materials.parameter_collection().vector(key)) {
        push_float4_table(L, *materialGlobal);
        return 1;
    }
    lua_pushnil(L);
    return 1;
}

int l_hud_set_interaction_prompt(lua_State* L) {
    impl_from_state(L)->hud.set_interaction_prompt(luaL_checkstring(L, 1));
    return 0;
}

int l_hud_set_tools(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    std::vector<ui::ToolWheelEntry> tools;
    const lua_Integer count = luaL_len(L, 1);
    for (lua_Integer i = 1; i <= count; ++i) {
        lua_rawgeti(L, 1, i);
        luaL_checktype(L, -1, LUA_TTABLE);
        lua_getfield(L, -1, "id");
        const char* toolId = luaL_checkstring(L, -1);
        lua_getfield(L, -2, "label");
        const char* label = luaL_checkstring(L, -1);
        lua_getfield(L, -3, "enabled");
        const bool enabled = lua_isnil(L, -1) ? true : (lua_toboolean(L, -1) != 0);
        tools.push_back({toolId, label, enabled});
        lua_pop(L, 4); // enabled, label, id, the entry table
    }
    impl_from_state(L)->hud.set_tools(std::move(tools));
    return 0;
}

int l_hud_select_next_tool(lua_State* L) {
    lua_pushboolean(L, impl_from_state(L)->hud.select_next_tool());
    return 1;
}

int l_hud_selected_tool(lua_State* L) {
    const auto tool = impl_from_state(L)->hud.selected_tool();
    if (!tool) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    lua_pushstring(L, tool->id.c_str()); lua_setfield(L, -2, "id");
    lua_pushstring(L, tool->label.c_str()); lua_setfield(L, -2, "label");
    lua_pushboolean(L, tool->enabled); lua_setfield(L, -2, "enabled");
    return 1;
}

// --- Master material / material instance bindings -------------------------------------

double read_number_field(lua_State* L, int tableIndex, const char* field, double defaultValue) {
    lua_getfield(L, tableIndex, field);
    const double value = lua_isnil(L, -1) ? defaultValue : luaL_checknumber(L, -1);
    lua_pop(L, 1);
    return value;
}
bool read_bool_field(lua_State* L, int tableIndex, const char* field, bool defaultValue) {
    lua_getfield(L, tableIndex, field);
    const bool value = lua_isnil(L, -1) ? defaultValue : (lua_toboolean(L, -1) != 0);
    lua_pop(L, 1);
    return value;
}
std::string read_string_field(lua_State* L, int tableIndex, const char* field, const char* defaultValue) {
    lua_getfield(L, tableIndex, field);
    std::string value = lua_isnil(L, -1) ? defaultValue : luaL_checkstring(L, -1);
    lua_pop(L, 1);
    return value;
}
// Reads a {x,y,z,w}-style array sub-table at `field`; missing components default to 0 except
// a missing 4th (alpha/w), which defaults to 1 (matching VoxelMaterialDefinition::baseColor's
// own default), since most callers writing {r,g,b} for an opaque color would otherwise get a
// silently-invisible (alpha=0) result.
Float4 read_float4_field(lua_State* L, int tableIndex, const char* field, Float4 defaultValue) {
    lua_getfield(L, tableIndex, field);
    if (lua_isnil(L, -1)) { lua_pop(L, 1); return defaultValue; }
    luaL_checktype(L, -1, LUA_TTABLE);
    Float4 result{0.0F, 0.0F, 0.0F, 1.0F};
    lua_rawgeti(L, -1, 1); result.x = static_cast<float>(luaL_optnumber(L, -1, 0.0)); lua_pop(L, 1);
    lua_rawgeti(L, -1, 2); result.y = static_cast<float>(luaL_optnumber(L, -1, 0.0)); lua_pop(L, 1);
    lua_rawgeti(L, -1, 3); result.z = static_cast<float>(luaL_optnumber(L, -1, 0.0)); lua_pop(L, 1);
    lua_rawgeti(L, -1, 4); result.w = static_cast<float>(luaL_optnumber(L, -1, 1.0)); lua_pop(L, 1);
    lua_pop(L, 1);
    return result;
}
MaterialShadingModel parse_shading_model(std::string_view name) {
    if (name == "unlit") return MaterialShadingModel::Unlit;
    if (name == "emissive") return MaterialShadingModel::Emissive;
    if (name == "subsurface") return MaterialShadingModel::Subsurface;
    if (name == "two_sided_foliage") return MaterialShadingModel::TwoSidedFoliage;
    if (name == "clear_coat") return MaterialShadingModel::ClearCoat;
    return MaterialShadingModel::StandardPBR;
}
MaterialGlobalCombine parse_global_combine(std::string_view name) {
    if (name == "add") return MaterialGlobalCombine::Add;
    if (name == "multiply") return MaterialGlobalCombine::Multiply;
    return MaterialGlobalCombine::Replace;
}
MaterialLayerBlendMode parse_layer_blend(std::string_view name) {
    if (name == "multiply") return MaterialLayerBlendMode::Multiply;
    if (name == "additive") return MaterialLayerBlendMode::Additive;
    return MaterialLayerBlendMode::Lerp;
}
MaterialBlendMode parse_blend_mode(std::string_view name) {
    if (name == "masked") return MaterialBlendMode::Masked;
    if (name == "translucent") return MaterialBlendMode::Translucent;
    return MaterialBlendMode::Opaque;
}

// Reads scalars/vectors/switches array sub-tables ({ {name=,default=,min=,max=}, ... }) at
// `field` into a MaterialParameterSchema. Used only for master material creation, where each
// entry needs several fields, hence array-of-tables rather than a plain name-keyed table.
void read_schema_field(lua_State* L, int tableIndex, MaterialParameterSchema& schema) {
    lua_getfield(L, tableIndex, "scalars");
    if (!lua_isnil(L, -1)) {
        luaL_checktype(L, -1, LUA_TTABLE);
        const lua_Integer count = luaL_len(L, -1);
        for (lua_Integer i = 1; i <= count; ++i) {
            lua_rawgeti(L, -1, i);
            luaL_checktype(L, -1, LUA_TTABLE);
            const int entry = lua_gettop(L);
            schema.scalars.push_back({
                read_string_field(L, entry, "name", ""),
                static_cast<float>(read_number_field(L, entry, "default", 0.0)),
                static_cast<float>(read_number_field(L, entry, "min", 0.0)),
                static_cast<float>(read_number_field(L, entry, "max", 1.0))});
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    lua_getfield(L, tableIndex, "vectors");
    if (!lua_isnil(L, -1)) {
        luaL_checktype(L, -1, LUA_TTABLE);
        const lua_Integer count = luaL_len(L, -1);
        for (lua_Integer i = 1; i <= count; ++i) {
            lua_rawgeti(L, -1, i);
            luaL_checktype(L, -1, LUA_TTABLE);
            const int entry = lua_gettop(L);
            schema.vectors.push_back({
                read_string_field(L, entry, "name", ""),
                read_float4_field(L, entry, "default", {1.0F, 1.0F, 1.0F, 1.0F})});
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    lua_getfield(L, tableIndex, "switches");
    if (!lua_isnil(L, -1)) {
        luaL_checktype(L, -1, LUA_TTABLE);
        const lua_Integer count = luaL_len(L, -1);
        for (lua_Integer i = 1; i <= count; ++i) {
            lua_rawgeti(L, -1, i);
            luaL_checktype(L, -1, LUA_TTABLE);
            const int entry = lua_gettop(L);
            schema.switches.push_back({read_string_field(L, entry, "name", ""), read_bool_field(L, entry, "default", false)});
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
}


void read_global_bindings(lua_State* L, int tableIndex, MasterMaterial& master) {
    lua_getfield(L, tableIndex, "global_scalars");
    if (!lua_isnil(L, -1)) {
        luaL_checktype(L, -1, LUA_TTABLE);
        const lua_Integer count = luaL_len(L, -1);
        for (lua_Integer i = 1; i <= count; ++i) {
            lua_rawgeti(L, -1, i); luaL_checktype(L, -1, LUA_TTABLE);
            const int entry = lua_gettop(L);
            master.globalScalars.push_back({
                read_string_field(L, entry, "parameter", ""),
                read_string_field(L, entry, "global", ""),
                parse_global_combine(read_string_field(L, entry, "combine", "replace"))});
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    lua_getfield(L, tableIndex, "global_vectors");
    if (!lua_isnil(L, -1)) {
        luaL_checktype(L, -1, LUA_TTABLE);
        const lua_Integer count = luaL_len(L, -1);
        for (lua_Integer i = 1; i <= count; ++i) {
            lua_rawgeti(L, -1, i); luaL_checktype(L, -1, LUA_TTABLE);
            const int entry = lua_gettop(L);
            master.globalVectors.push_back({
                read_string_field(L, entry, "parameter", ""),
                read_string_field(L, entry, "global", ""),
                parse_global_combine(read_string_field(L, entry, "combine", "multiply"))});
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
}

int l_create_master_material(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    MasterMaterial master;
    master.name = name;
    master.shadingModel = parse_shading_model(read_string_field(L, 2, "shading_model", "standard_pbr"));
    master.blendMode = parse_blend_mode(read_string_field(L, 2, "blend_mode", "opaque"));
    read_schema_field(L, 2, master.parameters);
    read_global_bindings(L, 2, master);

    std::string error;
    const MasterMaterialId id = impl_from_state(L)->materials.add_master(std::move(master), &error);
    if (id == kInvalidMasterMaterialId) {
        lua_pushnil(L);
        lua_pushstring(L, error.c_str());
        return 2;
    }
    lua_pushinteger(L, static_cast<lua_Integer>(id));
    return 1;
}

int l_create_material_instance(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    MaterialInstance instance;
    instance.name = read_string_field(L, 1, "name", "");
    instance.materialId = static_cast<MaterialId>(read_number_field(L, 1, "material_id", 0.0));
    instance.master = static_cast<MasterMaterialId>(read_number_field(L, 1, "master", 0.0));
    const double parent = read_number_field(L, 1, "parent", -1.0);
    if (parent >= 0.0) instance.parent = static_cast<MaterialInstanceId>(parent);
    instance.densityKilogramsPerCubicMeter = static_cast<float>(read_number_field(L, 1, "density", 1000.0));
    instance.structuralStrength = static_cast<float>(read_number_field(L, 1, "structural_strength", 1.0));
    instance.fractureResistance = static_cast<float>(read_number_field(L, 1, "fracture_resistance", 1.0));
    instance.flammability = static_cast<float>(read_number_field(L, 1, "flammability", 0.0));
    instance.thermalConductivity = static_cast<float>(read_number_field(L, 1, "thermal_conductivity", 0.0));
    instance.structural = read_bool_field(L, 1, "structural", true);

    lua_getfield(L, 1, "scalars");
    if (!lua_isnil(L, -1)) {
        luaL_checktype(L, -1, LUA_TTABLE);
        lua_pushnil(L);
        while (lua_next(L, -2) != 0) {
            const char* key = luaL_checkstring(L, -2);
            instance.scalarOverrides[key] = static_cast<float>(luaL_checknumber(L, -1));
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    lua_getfield(L, 1, "vectors");
    if (!lua_isnil(L, -1)) {
        luaL_checktype(L, -1, LUA_TTABLE);
        lua_pushnil(L);
        while (lua_next(L, -2) != 0) {
            const char* key = luaL_checkstring(L, -2);
            luaL_checktype(L, -1, LUA_TTABLE);
            Float4 value{0.0F, 0.0F, 0.0F, 1.0F};
            lua_rawgeti(L, -1, 1); value.x = static_cast<float>(luaL_optnumber(L, -1, 0.0)); lua_pop(L, 1);
            lua_rawgeti(L, -1, 2); value.y = static_cast<float>(luaL_optnumber(L, -1, 0.0)); lua_pop(L, 1);
            lua_rawgeti(L, -1, 3); value.z = static_cast<float>(luaL_optnumber(L, -1, 0.0)); lua_pop(L, 1);
            lua_rawgeti(L, -1, 4); value.w = static_cast<float>(luaL_optnumber(L, -1, 1.0)); lua_pop(L, 1);
            instance.vectorOverrides[key] = value;
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);

    lua_getfield(L, 1, "layers");
    if (!lua_isnil(L, -1)) {
        luaL_checktype(L, -1, LUA_TTABLE);
        const lua_Integer count = luaL_len(L, -1);
        for (lua_Integer i = 1; i <= count; ++i) {
            lua_rawgeti(L, -1, i); luaL_checktype(L, -1, LUA_TTABLE);
            const int entry = lua_gettop(L);
            VoxelMaterialLayer layer;
            layer.sourceMaterial = static_cast<MaterialId>(read_number_field(L, entry, "material_id", 0.0));
            layer.weight = static_cast<float>(read_number_field(L, entry, "weight", 1.0));
            layer.blendMode = parse_layer_blend(read_string_field(L, entry, "blend", "lerp"));
            layer.enabled = read_bool_field(L, entry, "enabled", true);
            instance.layers.push_back(layer);
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);

    std::string error;
    const MaterialInstanceId id = impl_from_state(L)->materials.add_instance(std::move(instance), &error);
    if (id == kInvalidMaterialInstanceId) {
        lua_pushnil(L);
        lua_pushstring(L, error.c_str());
        return 2;
    }
    lua_pushinteger(L, static_cast<lua_Integer>(id));
    return 1;
}

int l_set_material_parameter(lua_State* L) {
    const auto materialId = static_cast<MaterialId>(luaL_checkinteger(L, 1));
    const char* name = luaL_checkstring(L, 2);
    MaterialLibrary& materials = impl_from_state(L)->materials;
    std::string error;
    bool ok;
    if (lua_istable(L, 3)) {
        Float4 value{0.0F, 0.0F, 0.0F, 1.0F};
        lua_rawgeti(L, 3, 1); value.x = static_cast<float>(luaL_optnumber(L, -1, 0.0)); lua_pop(L, 1);
        lua_rawgeti(L, 3, 2); value.y = static_cast<float>(luaL_optnumber(L, -1, 0.0)); lua_pop(L, 1);
        lua_rawgeti(L, 3, 3); value.z = static_cast<float>(luaL_optnumber(L, -1, 0.0)); lua_pop(L, 1);
        lua_rawgeti(L, 3, 4); value.w = static_cast<float>(luaL_optnumber(L, -1, 1.0)); lua_pop(L, 1);
        ok = materials.set_runtime_vector(materialId, name, value, &error);
    } else {
        ok = materials.set_runtime_scalar(materialId, name, static_cast<float>(luaL_checknumber(L, 3)), &error);
    }
    if (!ok) {
        lua_pushboolean(L, 0);
        lua_pushstring(L, error.c_str());
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

int l_get_material_parameter(lua_State* L) {
    const auto materialId = static_cast<MaterialId>(luaL_checkinteger(L, 1));
    const char* name = luaL_checkstring(L, 2);
    const MaterialLibrary& materials = impl_from_state(L)->materials;
    if (const auto scalar = materials.runtime_scalar(materialId, name)) { lua_pushnumber(L, *scalar); return 1; }
    if (const auto vector = materials.runtime_vector(materialId, name)) { push_float3_table(L, {vector->x, vector->y, vector->z}); return 1; }
    // Not runtime-overridden: fall back to the instance-resolved value, checking the flat
    // VoxelMaterialDefinition for the small set of reserved names it actually stores.
    if (const VoxelMaterialDefinition* resolved = materials.resolved(materialId)) {
        const std::string_view field = name;
        if (field == kRoughnessParam) { lua_pushnumber(L, resolved->roughness); return 1; }
        if (field == kMetallicParam) { lua_pushnumber(L, resolved->metallic); return 1; }
        if (field == kSpecularParam) { lua_pushnumber(L, resolved->specular); return 1; }
        if (field == kSubsurfaceScatterDistanceParam) { lua_pushnumber(L, resolved->subsurfaceScatterDistanceMeters); return 1; }
        if (field == kClearCoatParam) { lua_pushnumber(L, resolved->clearCoat); return 1; }
        if (field == kClearCoatRoughnessParam) { lua_pushnumber(L, resolved->clearCoatRoughness); return 1; }
        if (field == kFoliageTransmittanceParam) { lua_pushnumber(L, resolved->foliageTransmittance); return 1; }
        if (field == kFoliageWrapParam) { lua_pushnumber(L, resolved->foliageWrap); return 1; }
        if (field == kTransmissionAnisotropyParam) { lua_pushnumber(L, resolved->transmissionAnisotropy); return 1; }
        if (field == kTransmissionRotationParam) { lua_pushnumber(L, resolved->transmissionRotationDegrees); return 1; }
        if (field == kTransmissionParam) { lua_pushnumber(L, resolved->transmission); return 1; }
        if (field == kIndexOfRefractionParam) { lua_pushnumber(L, resolved->indexOfRefraction); return 1; }
        if (field == kAttenuationDistanceParam) { lua_pushnumber(L, resolved->attenuationDistanceMeters); return 1; }
        if (field == kAttenuationColorParam) { push_float3_table(L, resolved->attenuationColor); return 1; }
        if (field == kBaseColorParam) { push_float4_table(L, resolved->baseColor); return 1; }
        if (field == kEmissiveParam) { push_float3_table(L, resolved->emissive); return 1; }
        if (field == kSubsurfaceColorParam) { push_float3_table(L, resolved->subsurfaceColor); return 1; }
        if (field == kFoliageColorParam) { push_float3_table(L, resolved->foliageColor); return 1; }
    }
    lua_pushnil(L);
    return 1;
}

int l_clear_material_parameters(lua_State* L) {
    const auto materialId = static_cast<MaterialId>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, impl_from_state(L)->materials.clear_runtime_overrides(materialId));
    return 1;
}

int l_set_material_layer_weight(lua_State* L) {
    const auto materialId = static_cast<MaterialId>(luaL_checkinteger(L, 1));
    const lua_Integer oneBased = luaL_checkinteger(L, 2);
    if (oneBased <= 0) { lua_pushboolean(L, 0); lua_pushstring(L, "layer index is one-based"); return 2; }
    std::string error;
    const bool ok = impl_from_state(L)->materials.set_runtime_layer_weight(
        materialId, static_cast<std::size_t>(oneBased - 1), static_cast<float>(luaL_checknumber(L, 3)), &error);
    lua_pushboolean(L, ok);
    if (!ok) { lua_pushstring(L, error.c_str()); return 2; }
    return 1;
}

int l_get_material_layer_weight(lua_State* L) {
    const auto materialId = static_cast<MaterialId>(luaL_checkinteger(L, 1));
    const lua_Integer oneBased = luaL_checkinteger(L, 2);
    if (oneBased <= 0) { lua_pushnil(L); return 1; }
    const auto value = impl_from_state(L)->materials.runtime_layer_weight(
        materialId, static_cast<std::size_t>(oneBased - 1));
    if (!value) { lua_pushnil(L); return 1; }
    lua_pushnumber(L, *value);
    return 1;
}

// --- Texturing controls on world objects (texture sets, displacement, surface patterns, layers
// with rules, weathering) and damage marks ------------------------------------------------------
// Lua is built as C here: luaL_check* and luaL_error longjmp, so they are only used before any
// C++ object with a destructor exists. Table fields are read with lua_to* and validated by hand,
// and failures return nil plus a message.

constexpr const char* kPatternNames[] = {"none", "wood", "leather", "paper", "mineral", "paint", "marble", "strata", "cellular"};
constexpr const char* kWeatheringNames[] = {"snow", "moss", "rust", "dust", "wetness", "edge_wear"};
constexpr const char* kBlendNames[] = {"lerp", "multiply", "additive"};

template <std::size_t N>
int name_index(const char* const (&names)[N], const char* text) noexcept {
    if (!text) return -1;
    for (std::size_t i = 0; i < N; ++i)
        if (std::strcmp(names[i], text) == 0) return static_cast<int>(i);
    return -1;
}

// Optional number field of the table at `index`: false when present but not a number.
bool table_number(lua_State* L, int index, const char* key, float& value) {
    lua_getfield(L, index, key);
    bool good = true;
    if (!lua_isnil(L, -1)) {
        int isNumber = 0;
        const lua_Number n = lua_tonumberx(L, -1, &isNumber);
        if (isNumber) value = static_cast<float>(n); else good = false;
    }
    lua_pop(L, 1);
    return good;
}
bool table_boolean(lua_State* L, int index, const char* key, bool& value) {
    lua_getfield(L, index, key);
    bool good = true;
    if (lua_isboolean(L, -1)) value = lua_toboolean(L, -1) != 0;
    else if (!lua_isnil(L, -1)) good = false;
    lua_pop(L, 1);
    return good;
}
// Optional string field; nullptr when absent. The pointer stays valid while the table is alive.
bool table_string(lua_State* L, int index, const char* key, const char*& value) {
    lua_getfield(L, index, key);
    bool good = true;
    if (lua_type(L, -1) == LUA_TSTRING) value = lua_tostring(L, -1);
    else if (!lua_isnil(L, -1)) good = false;
    lua_pop(L, 1);
    return good;
}
bool table_vector(lua_State* L, int index, const char* key, Float3& value) {
    lua_getfield(L, index, key);
    bool good = true;
    if (lua_istable(L, -1)) {
        const int at = lua_gettop(L);
        good = table_number(L, at, "x", value.x) && table_number(L, at, "y", value.y) && table_number(L, at, "z", value.z);
    } else if (!lua_isnil(L, -1)) {
        good = false;
    }
    lua_pop(L, 1);
    return good;
}
int push_failure(lua_State* L, const char* message) {
    lua_pushnil(L);
    lua_pushstring(L, message);
    return 2;
}

void push_layer_rules(lua_State* L, const MaterialLayerRules& r) {
    lua_newtable(L);
    push_float3_table(L, r.up); lua_setfield(L, -2, "up");
    const std::pair<const char*, float> fields[] = {
        {"slope_min", r.slopeMinCos}, {"slope_max", r.slopeMaxCos}, {"height_min", r.heightMinMeters}, {"height_max", r.heightMaxMeters},
        {"occlusion_min", r.occlusionMin}, {"occlusion_max", r.occlusionMax}, {"edge_width", r.edgeWidthMeters},
        {"base_height", r.baseHeightInfluence}, {"noise", r.noiseAmount}, {"noise_scale", r.noiseScaleMeters},
        {"softness", r.softness}, {"height_softness", r.heightSoftnessMeters}};
    for (const auto& [key, value] : fields) { lua_pushnumber(L, value); lua_setfield(L, -2, key); }
    lua_pushinteger(L, static_cast<lua_Integer>(r.seed)); lua_setfield(L, -2, "seed");
}

// Reads a rules table at `index` over `r` (fields absent keep their values); enables the rules.
bool read_layer_rules(lua_State* L, int index, MaterialLayerRules& r) {
    float seed = static_cast<float>(r.seed);
    const bool good = table_vector(L, index, "up", r.up) && table_number(L, index, "slope_min", r.slopeMinCos) &&
                      table_number(L, index, "slope_max", r.slopeMaxCos) && table_number(L, index, "height_min", r.heightMinMeters) &&
                      table_number(L, index, "height_max", r.heightMaxMeters) && table_number(L, index, "occlusion_min", r.occlusionMin) &&
                      table_number(L, index, "occlusion_max", r.occlusionMax) && table_number(L, index, "edge_width", r.edgeWidthMeters) &&
                      table_number(L, index, "base_height", r.baseHeightInfluence) && table_number(L, index, "noise", r.noiseAmount) &&
                      table_number(L, index, "noise_scale", r.noiseScaleMeters) && table_number(L, index, "softness", r.softness) &&
                      table_number(L, index, "height_softness", r.heightSoftnessMeters) && table_number(L, index, "seed", seed);
    if (!good || !(seed >= 0.0F) || seed > 4294967295.0F || std::floor(seed) != seed) return false;
    r.seed = static_cast<std::uint32_t>(seed);
    r.enabled = true;
    return true;
}

// world.get_material(id, material) -> table, or nil.
int l_get_material(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const lua_Integer slot = luaL_checkinteger(L, 2);
    const GameWorld& world = world_from_state(L);
    const auto table = world.object_materials(id);
    // Objects without a table (spawn_box) read as their default look until something edits them.
    const bool defaults = table.empty() && world.voxel_count(id).value_or(0U) > 0U;
    if (slot < 0 || (defaults ? slot > 255 : static_cast<std::size_t>(slot) >= table.size())) { lua_pushnil(L); return 1; }
    const VoxelMaterialDefinition fallback = defaults ? default_voxel_material(static_cast<MaterialId>(slot)) : VoxelMaterialDefinition{};
    const VoxelMaterialDefinition& m = defaults ? fallback : table[static_cast<std::size_t>(slot)];
    lua_newtable(L);
    lua_pushstring(L, m.name.c_str()); lua_setfield(L, -2, "name");
    lua_pushnumber(L, m.displacementDepthMeters); lua_setfield(L, -2, "displacement_depth");
    lua_pushstring(L, m.displacementMode == 1U ? "parallax" : "traced"); lua_setfield(L, -2, "displacement_mode");
    lua_pushnumber(L, m.textureTileMeters); lua_setfield(L, -2, "texture_tile");
    lua_pushnumber(L, m.textureSharpness); lua_setfield(L, -2, "texture_sharpness");
    lua_pushnumber(L, m.textureAntiTiling); lua_setfield(L, -2, "anti_tiling");
    lua_pushboolean(L, material_has_textures(m)); lua_setfield(L, -2, "has_texture_set");
    const MaterialSurfaceDetail& d = m.surfaceDetail;
    lua_pushstring(L, kPatternNames[std::min<unsigned>(static_cast<unsigned>(d.pattern), 8U)]); lua_setfield(L, -2, "pattern");
    lua_pushstring(L, d.space == SurfaceDetailSpace::World ? "world" : d.space == SurfaceDetailSpace::Object ? "object" : "uv"); lua_setfield(L, -2, "pattern_space");
    lua_pushnumber(L, d.periodMeters); lua_setfield(L, -2, "pattern_period");
    lua_pushnumber(L, d.grainStretch); lua_setfield(L, -2, "pattern_stretch");
    lua_pushinteger(L, static_cast<lua_Integer>(d.seed)); lua_setfield(L, -2, "pattern_seed");
    lua_pushnumber(L, d.colorVariation); lua_setfield(L, -2, "pattern_color_variation");
    lua_pushnumber(L, d.roughnessVariation); lua_setfield(L, -2, "pattern_roughness_variation");
    lua_pushnumber(L, d.bumpHeightMeters); lua_setfield(L, -2, "pattern_bump");
    lua_newtable(L);
    for (std::size_t i = 0; i < m.layers.size(); ++i) {
        const VoxelMaterialLayer& layer = m.layers[i];
        lua_newtable(L);
        lua_pushinteger(L, layer.sourceMaterial); lua_setfield(L, -2, "source");
        lua_pushnumber(L, layer.weight); lua_setfield(L, -2, "weight");
        lua_pushboolean(L, layer.enabled); lua_setfield(L, -2, "enabled");
        lua_pushstring(L, kBlendNames[static_cast<unsigned>(layer.blendMode) % 3U]); lua_setfield(L, -2, "blend");
        if (layer.rules.enabled) { push_layer_rules(L, layer.rules); lua_setfield(L, -2, "rules"); }
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1U));
    }
    lua_setfield(L, -2, "layers");
    return 1;
}

// world.set_material_texturing(id, material, {displacement_depth=, displacement_mode="traced"|
// "parallax", texture_tile=, texture_sharpness=, anti_tiling=, pattern="marble", pattern_space=
// "object"|"world", pattern_period=, pattern_stretch=, pattern_seed=, pattern_color_variation=,
// pattern_roughness_variation=, pattern_bump=}) -> true, or nil and a message. Absent fields keep
// their values; the whole change applies or nothing does.
int l_set_material_texturing(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const lua_Integer slot = luaL_checkinteger(L, 2);
    luaL_checktype(L, 3, LUA_TTABLE);
    const char* failure = nullptr;
    char message[160] = {};
    {
        GameWorld& world = world_from_state(L);
        (void)world.ensure_object_material_table(id);   // spawn_box objects get their default table
        const auto table = world.object_materials(id);
        if (slot < 0 || static_cast<std::size_t>(slot) >= table.size()) return push_failure(L, "no such object material");
        VoxelMaterialDefinition m = table[static_cast<std::size_t>(slot)];
        const char* mode = nullptr;
        const char* pattern = nullptr;
        const char* space = nullptr;
        float seed = static_cast<float>(m.surfaceDetail.seed);
        const bool read = table_number(L, 3, "displacement_depth", m.displacementDepthMeters) && table_string(L, 3, "displacement_mode", mode) &&
                          table_number(L, 3, "texture_tile", m.textureTileMeters) && table_number(L, 3, "texture_sharpness", m.textureSharpness) &&
                          table_number(L, 3, "anti_tiling", m.textureAntiTiling) && table_string(L, 3, "pattern", pattern) &&
                          table_string(L, 3, "pattern_space", space) && table_number(L, 3, "pattern_period", m.surfaceDetail.periodMeters) &&
                          table_number(L, 3, "pattern_stretch", m.surfaceDetail.grainStretch) && table_number(L, 3, "pattern_seed", seed) &&
                          table_number(L, 3, "pattern_color_variation", m.surfaceDetail.colorVariation) &&
                          table_number(L, 3, "pattern_roughness_variation", m.surfaceDetail.roughnessVariation) &&
                          table_number(L, 3, "pattern_bump", m.surfaceDetail.bumpHeightMeters);
        if (!read) failure = "a texturing field has the wrong type";
        else if (mode && std::strcmp(mode, "traced") != 0 && std::strcmp(mode, "parallax") != 0) failure = "displacement_mode is \"traced\" or \"parallax\"";
        else if (pattern && name_index(kPatternNames, pattern) < 0) failure = "unknown pattern";
        else if (space && std::strcmp(space, "object") != 0 && std::strcmp(space, "world") != 0) failure = "pattern_space is \"object\" or \"world\"";
        else if (!(seed >= 0.0F) || seed > 16777215.0F || std::floor(seed) != seed) failure = "pattern_seed must be a whole number";
        else {
            if (mode) m.displacementMode = std::strcmp(mode, "parallax") == 0 ? 1U : 0U;
            if (pattern) m.surfaceDetail.pattern = static_cast<SurfacePattern>(name_index(kPatternNames, pattern));
            if (space) m.surfaceDetail.space = std::strcmp(space, "world") == 0 ? SurfaceDetailSpace::World : SurfaceDetailSpace::Object;
            m.surfaceDetail.seed = static_cast<std::uint32_t>(seed);
            std::string error;
            if (!world.set_object_material(id, static_cast<std::size_t>(slot), std::move(m), &error)) {
                std::snprintf(message, sizeof message, "%s", error.c_str());
                failure = message;
            }
        }
    }
    if (failure) return push_failure(L, failure);
    lua_pushboolean(L, 1);
    return 1;
}

// world.add_weathering(id, material, kind, amount [, {seed=, up={x,y,z}}]) -> layer number, or nil
// and a message. kind: "snow", "moss", "rust", "dust", "wetness", "edge_wear".
int l_add_weathering(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const lua_Integer slot = luaL_checkinteger(L, 2);
    const char* kindName = luaL_checkstring(L, 3);
    const float amount = static_cast<float>(luaL_checknumber(L, 4));
    const int kind = name_index(kWeatheringNames, kindName);
    if (kind < 0) return push_failure(L, "unknown weathering kind");
    if (!(amount >= 0.0F && amount <= 1.0F)) return push_failure(L, "amount must be in [0,1]");
    float seed = 1.0F;
    Float3 up{0.0F, 1.0F, 0.0F};
    if (lua_istable(L, 5) && !(table_number(L, 5, "seed", seed) && table_vector(L, 5, "up", up)))
        return push_failure(L, "weathering options have the wrong type");
    if (!(seed >= 0.0F) || seed > 4294967295.0F || std::floor(seed) != seed) return push_failure(L, "seed must be a whole number");
    const char* failure = nullptr;
    char message[160] = {};
    lua_Integer layerNumber = 0;
    {
        GameWorld& world = world_from_state(L);
        (void)world.ensure_object_material_table(id);   // spawn_box objects get their default table
        const auto table = world.object_materials(id);
        if (slot < 0 || static_cast<std::size_t>(slot) >= table.size()) return push_failure(L, "no such object material");
        VoxelMaterialDefinition target = table[static_cast<std::size_t>(slot)];
        std::string error;
        if (target.layers.size() >= kMaximumVoxelMaterialLayers) failure = "the material already has four layers";
        else {
            WeatheringLayer recipe = make_weathering_layer(static_cast<WeatheringKind>(kind), amount, up, static_cast<std::uint32_t>(seed));
            const auto source = world.add_object_material(id, std::move(recipe.source), &error);
            if (!source) {
                std::snprintf(message, sizeof message, "%s", error.c_str());
                failure = message;
            } else {
                recipe.layer.sourceMaterial = static_cast<MaterialId>(*source);
                target.layers.push_back(recipe.layer);
                layerNumber = static_cast<lua_Integer>(target.layers.size());
                if (!world.set_object_material(id, static_cast<std::size_t>(slot), std::move(target), &error)) {
                    std::snprintf(message, sizeof message, "%s", error.c_str());
                    failure = message;
                }
            }
        }
    }
    if (failure) return push_failure(L, failure);
    lua_pushinteger(L, layerNumber);
    return 1;
}

// world.set_layer(id, material, layer, {weight=, enabled=, blend="lerp"|"multiply"|"additive",
// rules={...} | false}) -> true, or nil and a message. Rules fields: up, slope_min, slope_max,
// height_min, height_max, occlusion_min, occlusion_max, edge_width, base_height, noise,
// noise_scale, softness, height_softness, seed (dve/material_layer_rules.hpp). rules=false turns
// them off; a rules table changes only the fields it names.
int l_set_layer(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const lua_Integer slot = luaL_checkinteger(L, 2);
    const lua_Integer oneBased = luaL_checkinteger(L, 3);
    luaL_checktype(L, 4, LUA_TTABLE);
    const char* failure = nullptr;
    char message[160] = {};
    {
        GameWorld& world = world_from_state(L);
        (void)world.ensure_object_material_table(id);   // spawn_box objects get their default table
        const auto table = world.object_materials(id);
        if (slot < 0 || static_cast<std::size_t>(slot) >= table.size()) return push_failure(L, "no such object material");
        VoxelMaterialDefinition m = table[static_cast<std::size_t>(slot)];
        if (oneBased < 1 || static_cast<std::size_t>(oneBased) > m.layers.size()) return push_failure(L, "no such layer (layers are one-based)");
        VoxelMaterialLayer& layer = m.layers[static_cast<std::size_t>(oneBased - 1)];
        const char* blend = nullptr;
        bool read = table_number(L, 4, "weight", layer.weight) && table_boolean(L, 4, "enabled", layer.enabled) && table_string(L, 4, "blend", blend);
        lua_getfield(L, 4, "rules");
        if (lua_isboolean(L, -1) && !lua_toboolean(L, -1)) layer.rules.enabled = false;
        else if (lua_istable(L, -1)) read = read && read_layer_rules(L, lua_gettop(L), layer.rules);
        else if (!lua_isnil(L, -1)) read = false;
        lua_pop(L, 1);
        if (!read) failure = "a layer field has the wrong type";
        else if (blend && name_index(kBlendNames, blend) < 0) failure = "blend is \"lerp\", \"multiply\" or \"additive\"";
        else if (!material_layer_rules_valid(layer.rules)) failure = "layer rules are out of range";
        else {
            if (blend) layer.blendMode = static_cast<MaterialLayerBlendMode>(name_index(kBlendNames, blend));
            std::string error;
            if (!world.set_object_material(id, static_cast<std::size_t>(slot), std::move(m), &error)) {
                std::snprintf(message, sizeof message, "%s", error.c_str());
                failure = message;
            }
        }
    }
    if (failure) return push_failure(L, failure);
    lua_pushboolean(L, 1);
    return 1;
}

// world.remove_layer(id, material, layer) -> true, or nil and a message (the source slot stays).
int l_remove_layer(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const lua_Integer slot = luaL_checkinteger(L, 2);
    const lua_Integer oneBased = luaL_checkinteger(L, 3);
    const char* failure = nullptr;
    {
        GameWorld& world = world_from_state(L);
        (void)world.ensure_object_material_table(id);   // spawn_box objects get their default table
        const auto table = world.object_materials(id);
        if (slot < 0 || static_cast<std::size_t>(slot) >= table.size()) return push_failure(L, "no such object material");
        VoxelMaterialDefinition m = table[static_cast<std::size_t>(slot)];
        if (oneBased < 1 || static_cast<std::size_t>(oneBased) > m.layers.size()) return push_failure(L, "no such layer (layers are one-based)");
        m.layers.erase(m.layers.begin() + static_cast<std::ptrdiff_t>(oneBased - 1));
        if (!world.set_object_material(id, static_cast<std::size_t>(slot), std::move(m), nullptr)) failure = "the material could not be updated";
    }
    if (failure) return push_failure(L, failure);
    lua_pushboolean(L, 1);
    return 1;
}

// world.set_damage_marks({enabled=, exposure=, scorch=, cracks=, reach=, crack_reach=, max=})
// -> true, or nil and a message. Absent fields keep their values.
int l_set_damage_marks(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    GameWorld& world = world_from_state(L);
    SurfaceMarkSettings s = world.surface_mark_settings();
    float maximum = static_cast<float>(s.maximumMarks);
    const bool read = table_boolean(L, 1, "enabled", s.enabled) && table_number(L, 1, "exposure", s.exposure) &&
                      table_number(L, 1, "scorch", s.scorch) && table_number(L, 1, "cracks", s.cracks) &&
                      table_number(L, 1, "reach", s.reachScale) && table_number(L, 1, "crack_reach", s.crackReach) &&
                      table_number(L, 1, "max", maximum);
    if (!read) return push_failure(L, "a damage-mark field has the wrong type");
    if (!(maximum >= 0.0F) || maximum > 65536.0F || std::floor(maximum) != maximum) return push_failure(L, "max must be a whole number in [0,65536]");
    s.maximumMarks = static_cast<std::size_t>(maximum);
    if (!world.set_surface_mark_settings(s)) return push_failure(L, "damage-mark settings are out of range");
    lua_pushboolean(L, 1);
    return 1;
}

// world.get_damage_marks([id]) -> {enabled=, exposure=, scorch=, cracks=, reach=, crack_reach=,
// max=, marks={{id=, center={x,y,z} (object-local metres), radius=}, ...}} (one object's marks
// when id is given).
int l_get_damage_marks(lua_State* L) {
    const bool filter = !lua_isnoneornil(L, 1);
    const auto only = filter ? static_cast<GameObjectId>(luaL_checkinteger(L, 1)) : kInvalidGameObjectId;
    const GameWorld& world = world_from_state(L);
    const SurfaceMarkSettings& s = world.surface_mark_settings();
    lua_newtable(L);
    lua_pushboolean(L, s.enabled); lua_setfield(L, -2, "enabled");
    lua_pushnumber(L, s.exposure); lua_setfield(L, -2, "exposure");
    lua_pushnumber(L, s.scorch); lua_setfield(L, -2, "scorch");
    lua_pushnumber(L, s.cracks); lua_setfield(L, -2, "cracks");
    lua_pushnumber(L, s.reachScale); lua_setfield(L, -2, "reach");
    lua_pushnumber(L, s.crackReach); lua_setfield(L, -2, "crack_reach");
    lua_pushinteger(L, static_cast<lua_Integer>(s.maximumMarks)); lua_setfield(L, -2, "max");
    lua_newtable(L);
    lua_Integer n = 0;
    for (const SurfaceMark& m : world.surface_marks()) {
        if (filter && m.objectId != only) continue;
        lua_newtable(L);
        lua_pushinteger(L, static_cast<lua_Integer>(m.objectId)); lua_setfield(L, -2, "id");
        push_float3_table(L, m.centerMeters); lua_setfield(L, -2, "center");
        lua_pushnumber(L, m.radiusMeters); lua_setfield(L, -2, "radius");
        lua_rawseti(L, -2, ++n);
    }
    lua_setfield(L, -2, "marks");
    return 1;
}

// world.add_damage_mark(id, x, y, z, radius) -> true/false: a crater mark without carving.
int l_add_damage_mark(lua_State* L) {
    const auto id = static_cast<GameObjectId>(luaL_checkinteger(L, 1));
    const Float3 center = check_float3(L, 2);
    const float radius = static_cast<float>(luaL_checknumber(L, 5));
    lua_pushboolean(L, world_from_state(L).add_surface_mark(id, center, radius) ? 1 : 0);
    return 1;
}

// world.clear_damage_marks([id]): every mark, or one object's.
int l_clear_damage_marks(lua_State* L) {
    if (lua_isnoneornil(L, 1)) world_from_state(L).clear_surface_marks();
    else world_from_state(L).clear_surface_marks(static_cast<GameObjectId>(luaL_checkinteger(L, 1)));
    return 0;
}

// --- Render environment bindings (Material-Parameter-Collection / Godot-Environment-resource
// equivalent) -------------------------------------------------------------------------------

// Dials of the lights and of the eyes. docs/VEGETATION.md, "Kinds of light". Saved in this order: add new ones at the end.
using LightDials = std::array<std::pair<const char*, float*>, 58 + kWeatherDials.size()>;
LightDials light_dials(RenderEnvironment& e) {
    LightDials all{{
        {"LightLevel", &e.lightLevel}, {"LightWhiteKelvin", &e.lightWhiteKelvin}, {"LightFill", &e.lightFill}, {"NightBlue", &e.nightBlue}, {"StarLight", &e.starLight},
        {"LampKelvin", &e.lamp.kelvin}, {"LampConeDegrees", &e.lamp.coneDegrees}, {"LampReachMeters", &e.lamp.reachMeters}, {"LampRadiusMeters", &e.lamp.radiusMeters}, {"LampTurnDegrees", &e.lamp.turnDegrees}, {"LampTiltDegrees", &e.lamp.tiltDegrees},
        {"BlackLight", &e.blackLight.strength}, {"BlackLightShortwave", &e.blackLight.shortwave}, {"BlackLightViolet", &e.blackLight.violet}, {"BlackLightConeDegrees", &e.blackLight.coneDegrees}, {"BlackLightReachMeters", &e.blackLight.reachMeters}, {"BlackLightOffSeconds", &e.blackLight.offSeconds},
        {"SightLamp", &e.vision.lamp}, {"SightGain", &e.vision.gain}, {"SightGrain", &e.vision.grain}, {"AirCelsius", &e.vision.airCelsius}, {"SunCelsius", &e.vision.sunCelsius}, {"SkyCelsius", &e.vision.skyCelsius}, {"HeatLowCelsius", &e.vision.lowCelsius}, {"HeatHighCelsius", &e.vision.highCelsius},
        {"ScreenShadowMeters", &e.screenShadowMeters},
        {"Lamp2Level", &e.moreLamps[0].level}, {"Lamp2Kelvin", &e.moreLamps[0].lamp.kelvin}, {"Lamp2ConeDegrees", &e.moreLamps[0].lamp.coneDegrees}, {"Lamp2ReachMeters", &e.moreLamps[0].lamp.reachMeters}, {"Lamp2RadiusMeters", &e.moreLamps[0].lamp.radiusMeters}, {"Lamp2TurnDegrees", &e.moreLamps[0].lamp.turnDegrees}, {"Lamp2TiltDegrees", &e.moreLamps[0].lamp.tiltDegrees},
        {"Lamp3Level", &e.moreLamps[1].level}, {"Lamp3Kelvin", &e.moreLamps[1].lamp.kelvin}, {"Lamp3ConeDegrees", &e.moreLamps[1].lamp.coneDegrees}, {"Lamp3ReachMeters", &e.moreLamps[1].lamp.reachMeters}, {"Lamp3RadiusMeters", &e.moreLamps[1].lamp.radiusMeters}, {"Lamp3TurnDegrees", &e.moreLamps[1].lamp.turnDegrees}, {"Lamp3TiltDegrees", &e.moreLamps[1].lamp.tiltDegrees},
        {"Lamp4Level", &e.moreLamps[2].level}, {"Lamp4Kelvin", &e.moreLamps[2].lamp.kelvin}, {"Lamp4ConeDegrees", &e.moreLamps[2].lamp.coneDegrees}, {"Lamp4ReachMeters", &e.moreLamps[2].lamp.reachMeters}, {"Lamp4RadiusMeters", &e.moreLamps[2].lamp.radiusMeters}, {"Lamp4TurnDegrees", &e.moreLamps[2].lamp.turnDegrees}, {"Lamp4TiltDegrees", &e.moreLamps[2].lamp.tiltDegrees},
        {"FieldShadowMeters", &e.fieldShadowMeters}, {"FieldShadowCellMeters", &e.fieldCellMeters}, {"BlobShadows", &e.blobShadows}, {"PlanarShadows", &e.planarShadows}, {"PlanarShadowHeight", &e.planarShadowHeight}, {"LightProbeMeters", &e.lightProbeMeters}, {"VirtualShadowDetail", &e.virtualShadowDetail}, {"BakedShadowMeters", &e.bakedShadowMeters}, {"BakedCorners", &e.bakedCorners}, {"GemLight", &e.gemLight}, {"CloudSteps", &e.cloudSteps}}};
    for (std::size_t i = 0; i < kWeatherDials.size(); ++i) all[58U + i] = {kWeatherDials[i].scalar, &(e.weather.*kWeatherDials[i].value)};
    return all;
}
float* light_dial(RenderEnvironment& e, const std::string& name) {
    for (const auto& [own, dial] : light_dials(e)) if (name == own) return dial;
    return nullptr;
}

int l_set_environment_scalar(lua_State* L) {
    const std::string name = luaL_checkstring(L, 1);
    const float value = static_cast<float>(luaL_checknumber(L, 2));
    RenderEnvironment& environment = impl_from_state(L)->environment;
    const RenderEnvironment previous = environment;
    bool known = true;
    if (name == "SunIntensity") environment.sunIntensity = value;
    else if (name == "SubsurfaceMaxDistanceMeters") environment.subsurfaceMaxDistanceMeters = value;
    else if (name == "Exposure") environment.exposure = value;
    else if (name == "BloomThreshold") environment.bloomThreshold = value;
    else if (name == "BloomIntensity") environment.bloomIntensity = value;
    else if (name == "BloomRadius") environment.bloomRadius = value;
    else if (name == "LightingTimeSeconds")
      environment.lightingTimeSeconds = value;
    else if (name == "PathTraceRoulette")
      environment.pathTraceRoulette = value != 0;
    else if (name == "PathTraceBounces" || name == "PathTraceSamples" ||
             name == "LocalLightSamples") {
      if (!std::isfinite(value) || value < 0 || value > 256 ||
          std::floor(value) != value) {
        lua_pushboolean(L, 0);
        lua_pushstring(L, "lighting budget must be a bounded integer");
        return 2;
      }
      if (name == "PathTraceBounces")
        environment.pathTraceBounces = static_cast<std::uint32_t>(value);
      else if (name == "PathTraceSamples")
        environment.pathTraceSamples = static_cast<std::uint32_t>(value);
      else
        environment.localLightSamples = static_cast<std::uint32_t>(value);
    } else if (name == "GlobalIlluminationIntensity") environment.globalIlluminationIntensity = value;
    else if (name == "GlobalIlluminationMaxDistanceMeters") environment.globalIlluminationMaxDistanceMeters = value;
    else if (name == "GlobalIlluminationSamples" || name == "ShadowSamples" ||
             name == "AmbientOcclusionSamples" || name == "VolumetricFogSamples") {
        if (!std::isfinite(value) || value < 0.0F || value > 65536.0F) {
            lua_pushboolean(L, 0);
            lua_pushstring(L, "sample count must be a finite number in [0, 65536]");
            return 2;
        }
        const auto count = static_cast<std::uint32_t>(std::round(value));
        if (name == "GlobalIlluminationSamples") environment.globalIlluminationSamples = count;
        else if (name == "ShadowSamples") environment.shadowSamples = count;
        else if (name == "AmbientOcclusionSamples") environment.ambientOcclusionSamples = count;
        else environment.volumetricFogSamples = count;
    }
    else if (name == "ShadowStrength") environment.shadowStrength = value;
    else if (name == "ShadowSoftnessRadians") environment.shadowSoftnessRadians = value;
    else if (name == "ShadowMaxDistanceMeters") environment.shadowMaxDistanceMeters = value;
    else if (name == "ContactShadowDistanceMeters") environment.contactShadowDistanceMeters = value;
    else if (name == "ShadowBiasMeters") environment.shadowBiasMeters = value;
    else if (name == "AmbientOcclusionMaxDistanceMeters") environment.ambientOcclusionMaxDistanceMeters = value;
    else if (name == "FogDensityPerMeter") environment.fogDensityPerMeter = value;
    else if (name == "FogStartMeters") environment.fogStartMeters = value;
    else if (name == "AtmosphereRayleighScale") environment.atmosphereRayleighScale = value;
    else if (name == "AtmosphereMieScale") environment.atmosphereMieScale = value;
    else if (name == "AtmosphereOzoneScale") environment.atmosphereOzoneScale = value;
    else if (name == "AtmosphereMieAnisotropy") environment.atmosphereMieAnisotropy = value;
    else if (name == "AtmosphereGroundAlbedo") environment.atmosphereGroundAlbedo = value;
    else if (name == "ObserverAltitudeMeters") environment.observerAltitudeMeters = value;
    else if (name == "AerialPerspectiveScale") environment.aerialPerspectiveScale = value;
    else if (name == "SunDisc") environment.sunDisc = value;
    else if (float* dial = light_dial(environment, name)) *dial = value;
    else if (name == "FogHeightFalloffPerMeter") environment.fogHeightFalloffPerMeter = value;
    else if (name == "FogBaseHeightMeters") environment.fogBaseHeightMeters = value;
    else if (name == "VolumetricFogDensityPerMeter") environment.volumetricFogDensityPerMeter = value;
    else if (name == "VolumetricFogHeightFalloffPerMeter") environment.volumetricFogHeightFalloffPerMeter = value;
    else if (name == "VolumetricFogBaseHeightMeters") environment.volumetricFogBaseHeightMeters = value;
    else if (name == "VolumetricFogAnisotropy") environment.volumetricFogAnisotropy = value;
    else if (name == "VolumetricFogMaxDistanceMeters") environment.volumetricFogMaxDistanceMeters = value;
    else known = false;
    if (!known) {
        lua_pushboolean(L, 0);
        lua_pushstring(L, ("unknown environment scalar parameter \"" + name + "\"").c_str());
        return 2;
    }
    std::string error;
    if (!environment.validate(&error)) {
        environment = previous; // reject: leave the environment exactly as it was, not half-applied
        lua_pushboolean(L, 0);
        lua_pushstring(L, error.c_str());
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

int l_set_environment_vector(lua_State* L) {
    const std::string name = luaL_checkstring(L, 1);
    const Float3 value = {static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)),
                           static_cast<float>(luaL_checknumber(L, 4))};
    RenderEnvironment& environment = impl_from_state(L)->environment;
    const RenderEnvironment previous = environment;
    bool known = true;
    if (name == "SunDirection") environment.sunDirection = value;
    else if (name == "SunColor") environment.sunColor = value;
    else if (name == "SkyColor") environment.skyColor = value;
    else if (name == "GroundColor") environment.groundColor = value;
    else if (name == "GlobalTint") environment.globalTint = value;
    else if (name == "FogColor") environment.fogColor = value;
    else if (name == "LampPosition") { environment.lamp.place = value; environment.lamp.atEye = false; }
    else if (name == "LampBesideEye") { environment.lamp.beside = value; environment.lamp.atEye = true; }
    else if (name == "BlackLightPosition") { environment.blackLight.place = value; environment.blackLight.atEye = false; }
    else if (name == "VolumetricFogAlbedo") environment.volumetricFogAlbedo = value;
    else known = false;
    if (!known) {
        lua_pushboolean(L, 0);
        lua_pushstring(L, ("unknown environment vector parameter \"" + name + "\"").c_str());
        return 2;
    }
    std::string error;
    if (!environment.validate(&error)) {
        environment = previous;
        lua_pushboolean(L, 0);
        lua_pushstring(L, error.c_str());
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

int l_set_environment_tonemap_operator(lua_State* L) {
    const std::string name = luaL_checkstring(L, 1);
    RenderEnvironment& environment = impl_from_state(L)->environment;
    if (name == "aces") environment.tonemapOperator = TonemapOperator::ACES;
    else if (name == "reinhard") environment.tonemapOperator = TonemapOperator::Reinhard;
    else if (name == "clamp") environment.tonemapOperator = TonemapOperator::Clamp;
    else if (name == "agx") environment.tonemapOperator = TonemapOperator::AgX;
    else if (name == "pbr_neutral") environment.tonemapOperator = TonemapOperator::PBRNeutral;
    else {
        lua_pushboolean(L, 0);
        lua_pushstring(L, "tonemap operator must be \"aces\", \"reinhard\", \"clamp\", \"agx\", or \"pbr_neutral\"");
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

int l_set_environment_gi_mode(lua_State* L) {
    const std::string name = luaL_checkstring(L, 1);
    RenderEnvironment& environment = impl_from_state(L)->environment;
    if (name == "off") environment.globalIlluminationMode = GlobalIlluminationMode::Off;
    else if (name == "ambient") environment.globalIlluminationMode = GlobalIlluminationMode::AmbientHemisphere;
    else if (name == "voxel_one_bounce") environment.globalIlluminationMode = GlobalIlluminationMode::VoxelOneBounce;
    else if (name == "radiance_cascades") environment.globalIlluminationMode = GlobalIlluminationMode::RadianceCascades;
    else {
        lua_pushboolean(L, 0);
        lua_pushstring(L, "GI mode must be \"off\", \"ambient\", \"voxel_one_bounce\", or \"radiance_cascades\"");
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

int l_set_environment_shadow_mode(lua_State* L) {
    const std::string name = luaL_checkstring(L, 1);
    RenderEnvironment& environment = impl_from_state(L)->environment;
    if (name == "off") environment.shadowMode = ShadowMode::Off;
    else if (name == "hard") environment.shadowMode = ShadowMode::Hard;
    else if (name == "soft") environment.shadowMode = ShadowMode::Soft;
    else if (name == "contact") environment.shadowMode = ShadowMode::Contact;
    else if (name == "hybrid") environment.shadowMode = ShadowMode::Hybrid;
    else {
        lua_pushboolean(L, 0);
        lua_pushstring(L, "shadow mode must be \"off\", \"hard\", \"soft\", \"contact\", or \"hybrid\"");
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

// world.set_weather("storm"), world.set_weather("none"): the clouds and rain of docs/WEATHER_RENDERING.md; its dials are scalars, WeatherCover and so on
int l_set_weather(lua_State* L) {
    const auto sky = find_weather_sky(luaL_checkstring(L, 1));
    if (!sky) { lua_pushboolean(L, 0); lua_pushstring(L, "no weather has that name"); return 2; }
    impl_from_state(L)->environment.weather.sky = *sky; lua_pushboolean(L, 1); return 1;
}
// world.set_look("golden-hour"), world.set_look("golden-hour", "film"): sun, sky, weather, air and shadows that go together (docs/SCENE_LOOKS.md)
int l_set_look(lua_State* L) {
    std::string name = luaL_checkstring(L, 1); if (!lua_isnoneornil(L, 2)) name += std::string(":") + luaL_checkstring(L, 2);
    std::size_t look{}; LookMake make{};
    if (!parse_scene_look(name, look, make)) { lua_pushboolean(L, 0); lua_pushstring(L, ("a look is one of " + scene_look_names() + "; its make game or film").c_str()); return 2; }
    apply_scene_look(look, make, impl_from_state(L)->environment); lua_pushboolean(L, 1); return 1;
}
// world.strike_lightning(x, z): a bolt comes down there, or on the highest thing that is near enough
int l_strike_lightning(lua_State* L) {
    const auto x = static_cast<float>(luaL_checknumber(L, 1)), z = static_cast<float>(luaL_checknumber(L, 2)); if (!std::isfinite(x) || !std::isfinite(z) || std::abs(x) > 1.0e6F || std::abs(z) > 1.0e6F) { lua_pushboolean(L, 0); lua_pushstring(L, "x and z in metres are needed"); return 2; }
    auto& call = impl_from_state(L)->environment.calledLightning; ++call.count; call.x = x; call.z = z; lua_pushboolean(L, 1); return 1;
}
// world.weather_at(seconds): what the weather "auto" is then at the place that the scalars WeatherLatitude and so on name, for forecasts
int l_weather_at(lua_State* L) {
    const double seconds = luaL_checknumber(L, 1); const RenderEnvironment& e = impl_from_state(L)->environment;
    if (!std::isfinite(seconds) || std::abs(seconds) > 1.0e9) { lua_pushnil(L); lua_pushstring(L, "a time in seconds is needed"); return 2; }
    const AutoWeather w = auto_weather(e.weather, seconds, e.sunDirection.y); lua_newtable(L);
    lua_pushstring(L, weather_sky_name(w.settings.sky)); lua_setfield(L, -2, "weather");
    lua_pushstring(L, kCloudKindNames[static_cast<std::size_t>(w.kind)]); lua_setfield(L, -2, "clouds");
    const std::array<std::pair<const char*, float>, 6> values{{{"base_meters", w.baseMeters}, {"rain", w.settings.rain}, {"temperature", w.air.celsius}, {"dew_point", w.air.dewCelsius}, {"humidity", w.air.humidity}, {"cover", w.air.cover}}};
    for (const auto& [name, value] : values) { lua_pushnumber(L, value); lua_setfield(L, -2, name); }
    lua_newtable(L); for (std::size_t i = 0; i < kCloudKinds; ++i) { lua_pushnumber(L, w.odds[i]); lua_setfield(L, -2, kCloudKindNames[i]); } lua_setfield(L, -2, "odds");
    return 1;
}
// world.set_light("candle"), world.set_light("scene"): which light shines. world.set_sight("heat"): how the picture is seen.
// world.set_shadow_filter("pcf" | "pcss" [, taps])
int l_set_shadow_filter(lua_State* L) {
    const std::string name = luaL_checkstring(L, 1); const double taps = luaL_optnumber(L, 2, 16.0);
    if ((name != "pcf" && name != "pcss") || !(taps >= 4.0 && taps <= 64.0)) { lua_pushboolean(L, 0); lua_pushstring(L, "shadow filter is \"pcf\" or \"pcss\", with 4 to 64 taps"); return 2; }
    auto& e = impl_from_state(L)->environment; e.shadowFilter = name == "pcf" ? RenderEnvironment::ShadowFilter::Pcf : RenderEnvironment::ShadowFilter::Pcss; e.shadowTaps = static_cast<std::uint32_t>(taps);
    lua_pushboolean(L, 1); return 1;
}
// world.set_virtual_shadows(true): the sun's shadows as fine as the picture, near and far
int l_set_virtual_shadows(lua_State* L) { impl_from_state(L)->environment.virtualShadows = lua_toboolean(L, 1) != 0; return 0; }
// world.set_stencil_shadows(true): perfectly sharp ones, cut from the triangles
int l_set_stencil_shadows(lua_State* L) { impl_from_state(L)->environment.stencilShadows = lua_toboolean(L, 1) != 0; return 0; }
// world.set_ray_traced_shadows(on, [rays]) -> false when the number of rays is not in 1..64
int l_set_ray_traced_shadows(lua_State* L) {
    const lua_Integer rays = luaL_optinteger(L, 2, 0); if (rays < 0 || rays > 64) { lua_pushboolean(L, 0); return 1; }
    auto& e = impl_from_state(L)->environment; e.rayTracedShadows = lua_toboolean(L, 1) != 0; if (rays > 0) e.shadowRays = static_cast<std::uint32_t>(rays);
    lua_pushboolean(L, 1); return 1;
}
// world.set_shadow_maps(false): shadows only from distance fields, spots and the flat ones
int l_set_shadow_maps(lua_State* L) { impl_from_state(L)->environment.shadowMaps = lua_toboolean(L, 1) != 0; return 0; }
// world.set_extra_lamp(n, "candle", x, y, z) for n from 2 to 4; "off" puts it out. Its dials: Lamp2Level, Lamp2ConeDegrees ...
int l_set_extra_lamp(lua_State* L) {
    const lua_Integer n = luaL_checkinteger(L, 1); const std::string name = luaL_checkstring(L, 2); const auto kind = render::find_light_kind(name);
    const bool lamp = kind && *kind >= RenderEnvironment::LightKind::Led && *kind <= RenderEnvironment::LightKind::Candle;
    if (n < 2 || n > 4 || (!lamp && name != "off")) { lua_pushboolean(L, 0); lua_pushstring(L, "extra lamps are 2 to 4: led, limelight, incandescent, candle or off"); return 2; }
    auto& m = impl_from_state(L)->environment.moreLamps[static_cast<std::size_t>(n - 2)];
    if (lamp) { const Float3 at{static_cast<float>(luaL_checknumber(L, 3)), static_cast<float>(luaL_checknumber(L, 4)), static_cast<float>(luaL_checknumber(L, 5))}; m.kind = *kind; m.lamp.atEye = false; m.lamp.place = at; }
    else m.kind = RenderEnvironment::LightKind::Scene;
    lua_pushboolean(L, 1); return 1;
}
int l_set_light(lua_State* L) {
    const auto kind = render::find_light_kind(luaL_checkstring(L, 1));
    if (!kind) { lua_pushboolean(L, 0); lua_pushstring(L, ("light must be one of " + render::light_kind_names()).c_str()); return 2; }
    impl_from_state(L)->environment.lightKind = *kind;
    lua_pushboolean(L, 1);
    return 1;
}
int l_set_sight(lua_State* L) {
    const auto sight = render::find_sight(luaL_checkstring(L, 1));
    if (!sight) { lua_pushboolean(L, 0); lua_pushstring(L, ("sight must be one of " + render::sight_names()).c_str()); return 2; }
    impl_from_state(L)->environment.vision.sight = *sight;
    lua_pushboolean(L, 1);
    return 1;
}

int l_set_environment_sky_mode(lua_State* L) {
    const std::string name = luaL_checkstring(L, 1);
    RenderEnvironment& environment = impl_from_state(L)->environment;
    if (name == "colors") environment.skyMode = SkyMode::Colors;
    else if (name == "physical") environment.skyMode = SkyMode::Physical;
    else {
        lua_pushboolean(L, 0);
        lua_pushstring(L, "sky mode must be \"colors\" or \"physical\"");
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

// Replace/append a one-based scene light. nil removes it; index == count+1
// appends.
int l_set_scene_light(lua_State *L) {
  auto &env = impl_from_state(L)->environment;
  const auto index = luaL_checkinteger(L, 1);
  if (index < 1 || static_cast<std::size_t>(index) > env.lights.size() + 1 ||
      index > 4096) {
    lua_pushboolean(L, 0);
    return 1;
  }
  auto next = env;
  if (lua_isnil(L, 2)) {
    if (static_cast<std::size_t>(index) > next.lights.size()) {
      lua_pushboolean(L, 0);
      return 1;
    }
    next.lights.erase(next.lights.begin() + index - 1);
  } else {
    luaL_checktype(L, 2, LUA_TTABLE);
    SceneLight light;
    const auto number = [&](const char *key, float &value) {
      lua_getfield(L, 2, key);
      if (!lua_isnil(L, -1))
        value = static_cast<float>(luaL_checknumber(L, -1));
      lua_pop(L, 1);
    };
    const auto vector = [&](const char *key, Float3 &value) {
      lua_getfield(L, 2, key);
      if (!lua_isnil(L, -1)) {
        luaL_checktype(L, -1, LUA_TTABLE);
        lua_getfield(L, -1, "x");
        value.x = static_cast<float>(luaL_checknumber(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, -1, "y");
        value.y = static_cast<float>(luaL_checknumber(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, -1, "z");
        value.z = static_cast<float>(luaL_checknumber(L, -1));
        lua_pop(L, 1);
      }
      lua_pop(L, 1);
    };
    lua_getfield(L, 2, "kind");
    if (!lua_isnil(L, -1)) {
      const std::string kind = luaL_checkstring(L, -1);
      if (kind == "point")
        light.kind = SceneLightKind::Point;
      else if (kind == "spot")
        light.kind = SceneLightKind::Spot;
      else if (kind == "quad")
        light.kind = SceneLightKind::Quad;
      else if (kind == "disc")
        light.kind = SceneLightKind::Disc;
      else if (kind == "candle")
        light.kind = SceneLightKind::Candle;
      else {
        lua_pop(L, 1);
        lua_pushboolean(L, 0);
        return 1;
      }
    }
    lua_pop(L, 1);
    vector("position", light.positionMeters);
    vector("direction", light.direction);
    vector("edge_u", light.edgeU);
    vector("edge_v", light.edgeV);
    vector("color", light.color);
    number("intensity", light.intensity);
    number("inner_cone", light.innerConeRadians);
    number("outer_cone", light.outerConeRadians);
    number("flicker_amount", light.flickerAmount);
    number("flicker_frequency", light.flickerFrequencyHz);
    lua_getfield(L, 2, "seed");
    if (!lua_isnil(L, -1)) {
      auto seed = luaL_checkinteger(L, -1);
      if (seed < 0 || static_cast<unsigned long long>(seed) > 0xffffffffULL) {
        lua_pop(L, 1);
        lua_pushboolean(L, 0);
        return 1;
      }
      light.seed = static_cast<std::uint32_t>(seed);
    }
    lua_pop(L, 1);
    lua_getfield(L, 2, "two_sided");
    light.twoSided = lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    if (static_cast<std::size_t>(index) > next.lights.size())
      next.lights.push_back(light);
    else
      next.lights[index - 1] = light;
  }
  std::string error;
  if (!next.validate(&error)) {
    lua_pushboolean(L, 0);
    lua_pushstring(L, error.c_str());
    return 2;
  }
  env = std::move(next);
  lua_pushboolean(L, 1);
  return 1;
}

int l_get_environment(lua_State* L) {
    const RenderEnvironment& environment = impl_from_state(L)->environment;
    lua_newtable(L);
    lua_pushinteger(L, environment.pathTraceBounces);
    lua_setfield(L, -2, "path_trace_bounces");
    lua_pushinteger(L, environment.pathTraceSamples);
    lua_setfield(L, -2, "path_trace_samples");
    lua_pushinteger(L, environment.localLightSamples);
    lua_setfield(L, -2, "local_light_samples");
    lua_pushinteger(L, static_cast<lua_Integer>(environment.lights.size()));
    lua_setfield(L, -2, "scene_light_count");
    lua_pushboolean(L, environment.pathTraceRoulette);
    lua_setfield(L, -2, "path_trace_roulette");
    lua_pushnumber(L, environment.lightingTimeSeconds);
    lua_setfield(L, -2, "lighting_time_seconds");
    lua_pushstring(L, std::string(render::light_kind_name(environment.lightKind)).c_str()); lua_setfield(L, -2, "light");
    lua_pushstring(L, std::string(render::sight_name(environment.vision.sight)).c_str()); lua_setfield(L, -2, "sight");
    push_float3_table(L, environment.sunDirection); lua_setfield(L, -2, "sun_direction");
    lua_pushnumber(L, environment.sunIntensity); lua_setfield(L, -2, "sun_intensity");
    push_float3_table(L, environment.sunColor); lua_setfield(L, -2, "sun_color");
    push_float3_table(L, environment.skyColor); lua_setfield(L, -2, "sky_color");
    push_float3_table(L, environment.groundColor); lua_setfield(L, -2, "ground_color");
    push_float3_table(L, environment.globalTint); lua_setfield(L, -2, "global_tint");
    lua_pushnumber(L, environment.exposure); lua_setfield(L, -2, "exposure");
    lua_pushnumber(L, environment.bloomThreshold); lua_setfield(L, -2, "bloom_threshold");
    lua_pushnumber(L, environment.bloomIntensity); lua_setfield(L, -2, "bloom_intensity");
    lua_pushnumber(L, environment.bloomRadius); lua_setfield(L, -2, "bloom_radius");
    lua_pushnumber(L, environment.subsurfaceMaxDistanceMeters); lua_setfield(L, -2, "subsurface_max_distance_meters");
    const char* giName = environment.globalIlluminationMode == GlobalIlluminationMode::Off ? "off"
                         : environment.globalIlluminationMode == GlobalIlluminationMode::AmbientHemisphere ? "ambient"
                         : environment.globalIlluminationMode == GlobalIlluminationMode::RadianceCascades ? "radiance_cascades"
                         : "voxel_one_bounce";
    lua_pushstring(L, giName); lua_setfield(L, -2, "global_illumination_mode");
    lua_pushnumber(L, environment.globalIlluminationIntensity); lua_setfield(L, -2, "global_illumination_intensity");
    lua_pushnumber(L, environment.globalIlluminationMaxDistanceMeters); lua_setfield(L, -2, "global_illumination_max_distance_meters");
    lua_pushinteger(L, environment.globalIlluminationSamples); lua_setfield(L, -2, "global_illumination_samples");
    const char* shadowName = environment.shadowMode == ShadowMode::Off ? "off"
                             : environment.shadowMode == ShadowMode::Hard ? "hard"
                             : environment.shadowMode == ShadowMode::Soft ? "soft"
                             : environment.shadowMode == ShadowMode::Contact ? "contact" : "hybrid";
    lua_pushstring(L, shadowName); lua_setfield(L, -2, "shadow_mode");
    lua_pushnumber(L, environment.shadowStrength); lua_setfield(L, -2, "shadow_strength");
    lua_pushnumber(L, environment.shadowSoftnessRadians); lua_setfield(L, -2, "shadow_softness_radians");
    lua_pushinteger(L, environment.shadowSamples); lua_setfield(L, -2, "shadow_samples");
    lua_pushinteger(L, environment.ambientOcclusionSamples); lua_setfield(L, -2, "ambient_occlusion_samples");
    lua_pushnumber(L, environment.ambientOcclusionMaxDistanceMeters); lua_setfield(L, -2, "ambient_occlusion_max_distance_meters");
    lua_pushnumber(L, environment.fogDensityPerMeter); lua_setfield(L, -2, "fog_density_per_meter");
    lua_pushnumber(L, environment.fogStartMeters); lua_setfield(L, -2, "fog_start_meters");
    lua_pushnumber(L, environment.fogHeightFalloffPerMeter); lua_setfield(L, -2, "fog_height_falloff_per_meter");
    lua_pushnumber(L, environment.fogBaseHeightMeters); lua_setfield(L, -2, "fog_base_height_meters");
    push_float3_table(L, environment.fogColor); lua_setfield(L, -2, "fog_color");
    lua_pushstring(L, environment.skyMode == SkyMode::Physical ? "physical" : "colors"); lua_setfield(L, -2, "sky_mode");
    lua_pushstring(L, weather_sky_name(environment.weather.sky)); lua_setfield(L, -2, "weather");
    for (const WeatherDial& dial : kWeatherDials) { lua_pushnumber(L, environment.weather.*dial.value); lua_setfield(L, -2, (std::string("weather_") + dial.name).c_str()); }
    lua_pushnumber(L, environment.cloudSteps); lua_setfield(L, -2, "cloud_steps");
    lua_pushnumber(L, environment.atmosphereRayleighScale); lua_setfield(L, -2, "atmosphere_rayleigh_scale");
    lua_pushnumber(L, environment.atmosphereMieScale); lua_setfield(L, -2, "atmosphere_mie_scale");
    lua_pushnumber(L, environment.atmosphereOzoneScale); lua_setfield(L, -2, "atmosphere_ozone_scale");
    lua_pushnumber(L, environment.atmosphereMieAnisotropy); lua_setfield(L, -2, "atmosphere_mie_anisotropy");
    lua_pushnumber(L, environment.atmosphereGroundAlbedo); lua_setfield(L, -2, "atmosphere_ground_albedo");
    lua_pushnumber(L, environment.observerAltitudeMeters); lua_setfield(L, -2, "observer_altitude_meters");
    lua_pushnumber(L, environment.aerialPerspectiveScale); lua_setfield(L, -2, "aerial_perspective_scale");
    lua_pushnumber(L, environment.sunDisc); lua_setfield(L, -2, "sun_disc");
    lua_pushnumber(L, environment.volumetricFogDensityPerMeter); lua_setfield(L, -2, "volumetric_fog_density_per_meter");
    lua_pushnumber(L, environment.volumetricFogHeightFalloffPerMeter); lua_setfield(L, -2, "volumetric_fog_height_falloff_per_meter");
    lua_pushnumber(L, environment.volumetricFogBaseHeightMeters); lua_setfield(L, -2, "volumetric_fog_base_height_meters");
    push_float3_table(L, environment.volumetricFogAlbedo); lua_setfield(L, -2, "volumetric_fog_albedo");
    lua_pushnumber(L, environment.volumetricFogAnisotropy); lua_setfield(L, -2, "volumetric_fog_anisotropy");
    lua_pushnumber(L, environment.volumetricFogMaxDistanceMeters); lua_setfield(L, -2, "volumetric_fog_max_distance_meters");
    lua_pushinteger(L, environment.volumetricFogSamples); lua_setfield(L, -2, "volumetric_fog_samples");
    lua_pushnumber(L, environment.shadowMaxDistanceMeters); lua_setfield(L, -2, "shadow_max_distance_meters");
    lua_pushnumber(L, environment.contactShadowDistanceMeters); lua_setfield(L, -2, "contact_shadow_distance_meters");
    lua_pushnumber(L, environment.shadowBiasMeters); lua_setfield(L, -2, "shadow_bias_meters");
    const char* tonemapName = environment.tonemapOperator == TonemapOperator::ACES ? "aces"
                              : environment.tonemapOperator == TonemapOperator::Reinhard ? "reinhard"
                              : environment.tonemapOperator == TonemapOperator::Clamp ? "clamp"
                              : environment.tonemapOperator == TonemapOperator::AgX ? "agx" : "pbr_neutral";
    lua_pushstring(L, tonemapName); lua_setfield(L, -2, "tonemap_operator");
    return 1;
}


int l_camera_force_live(lua_State* L) {
    const auto viewport = static_cast<camera::CameraViewportId>(luaL_checkinteger(L, 1));
    const auto rig = static_cast<camera::CameraRigId>(luaL_checkinteger(L, 2));
    const bool cut = lua_toboolean(L, 3) != 0;
    auto* director = world_from_state(L).cameras().director(viewport);
    lua_pushboolean(L, director && director->force_live(rig, cut));
    return 1;
}

int l_camera_clear_forced_live(lua_State* L) {
    const auto viewport = static_cast<camera::CameraViewportId>(luaL_checkinteger(L, 1));
    const bool cut = lua_toboolean(L, 2) != 0;
    auto* director = world_from_state(L).cameras().director(viewport);
    if (!director) { lua_pushboolean(L, 0); return 1; }
    director->clear_forced_live(cut);
    lua_pushboolean(L, 1);
    return 1;
}

int l_camera_set_state(lua_State* L) {
    const auto viewport = static_cast<camera::CameraViewportId>(luaL_checkinteger(L, 1));
    const char* state = luaL_checkstring(L, 2);
    auto* director = world_from_state(L).cameras().director(viewport);
    lua_pushboolean(L, director && director->set_state(state));
    return 1;
}

int l_camera_start_shake(lua_State* L) {
    const auto viewport = static_cast<camera::CameraViewportId>(luaL_checkinteger(L, 1));
    camera::CameraShake shake;
    shake.id = static_cast<camera::CameraShakeId>(luaL_checkinteger(L, 2));
    const float position = static_cast<float>(luaL_checknumber(L, 3));
    const float rotationDegrees = static_cast<float>(luaL_checknumber(L, 4));
    shake.durationSeconds = static_cast<float>(luaL_checknumber(L, 5));
    shake.frequencyHertz = static_cast<float>(luaL_optnumber(L, 6, 12.0));
    shake.positionAmplitudeMeters = {position, position, position};
    const float rotation = rotationDegrees * camera::kDegreesToRadians;
    shake.rotationAmplitudeRadians = {rotation, rotation, rotation * 0.6F};
    shake.blendInSeconds = std::min(0.05F, shake.durationSeconds * 0.2F);
    shake.blendOutSeconds = std::min(0.12F, shake.durationSeconds * 0.35F);
    auto* director = world_from_state(L).cameras().director(viewport);
    std::string error;
    if (!director || !director->start_shake(shake, &error)) {
        lua_pushboolean(L, 0);
        lua_pushstring(L, director ? error.c_str() : "unknown camera viewport");
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

int l_camera_stop_shake(lua_State* L) {
    const auto viewport = static_cast<camera::CameraViewportId>(luaL_checkinteger(L, 1));
    const auto shake = static_cast<camera::CameraShakeId>(luaL_checkinteger(L, 2));
    auto* director = world_from_state(L).cameras().director(viewport);
    lua_pushboolean(L, director && director->stop_shake(shake));
    return 1;
}

int l_camera_load_sequence(lua_State* L) {
    const auto viewport = static_cast<camera::CameraViewportId>(luaL_checkinteger(L, 1));
    const char* rawPath = luaL_checkstring(L, 2);
    std::string text;
    if (const ContentSource* content = impl_from_state(L)->content) {
        ContentError readError;
        auto loaded = content->read_text(rawPath, &readError);
        if (!loaded) {
            lua_pushboolean(L, 0); lua_pushstring(L, "could not open camera sequence"); return 2;
        }
        text = std::move(*loaded);
    } else {
        std::ifstream input(std::filesystem::path(rawPath), std::ios::binary);
        if (!input) {
            lua_pushboolean(L, 0); lua_pushstring(L, "could not open camera sequence"); return 2;
        }
        std::ostringstream buffer; buffer << input.rdbuf();
        text = buffer.str();
    }
    std::string error;
    const auto sequence = camera::CameraSequence::parse(text, &error);
    if (!sequence || !world_from_state(L).cameras().set_sequence(viewport, *sequence, &error)) {
        lua_pushboolean(L, 0); lua_pushstring(L, error.c_str()); return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

int l_camera_play_sequence(lua_State* L) {
    const auto viewport = static_cast<camera::CameraViewportId>(luaL_checkinteger(L, 1));
    const bool loop = lua_toboolean(L, 2) != 0;
    lua_pushboolean(L, world_from_state(L).cameras().play_sequence(viewport, loop));
    return 1;
}
int l_camera_pause_sequence(lua_State* L) {
    const auto viewport = static_cast<camera::CameraViewportId>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, world_from_state(L).cameras().pause_sequence(viewport)); return 1;
}
int l_camera_stop_sequence(lua_State* L) {
    const auto viewport = static_cast<camera::CameraViewportId>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, world_from_state(L).cameras().stop_sequence(viewport)); return 1;
}
int l_camera_seek_sequence(lua_State* L) {
    const auto viewport = static_cast<camera::CameraViewportId>(luaL_checkinteger(L, 1));
    const float time = static_cast<float>(luaL_checknumber(L, 2));
    lua_pushboolean(L, world_from_state(L).cameras().seek_sequence(viewport, time)); return 1;
}

int l_camera_set_accessibility(lua_State* L) {
    const std::string preset = luaL_checkstring(L, 1);
    camera::CameraAccessibilitySettings settings;
    if (preset == "standard") settings.preset = camera::CameraAccessibilityPreset::Standard;
    else if (preset == "reduced_motion") settings.preset = camera::CameraAccessibilityPreset::ReducedMotion;
    else if (preset == "photosensitive") settings.preset = camera::CameraAccessibilityPreset::Photosensitive;
    else { lua_pushboolean(L, 0); lua_pushstring(L, "unknown camera accessibility preset"); return 2; }
    settings.horizonLock = lua_toboolean(L, 2) != 0;
    settings.motionScale = static_cast<float>(luaL_optnumber(L, 3, 1.0));
    settings.shakeScale = static_cast<float>(luaL_optnumber(L, 4, 1.0));
    settings.bloomScale = static_cast<float>(luaL_optnumber(L, 5, 1.0));
    settings.maximumDepthOfFieldWeight = static_cast<float>(luaL_optnumber(L, 6, 1.0));
    std::string error;
    if (!world_from_state(L).cameras().set_accessibility(settings, &error)) {
        lua_pushboolean(L, 0); lua_pushstring(L, error.c_str()); return 2;
    }
    lua_pushboolean(L, 1); return 1;
}

int l_camera_get_accessibility(lua_State* L) {
    const auto& settings = world_from_state(L).cameras().accessibility();
    const char* preset = settings.preset == camera::CameraAccessibilityPreset::Standard ? "standard"
        : settings.preset == camera::CameraAccessibilityPreset::ReducedMotion ? "reduced_motion"
        : "photosensitive";
    lua_newtable(L);
    lua_pushstring(L, preset); lua_setfield(L, -2, "preset");
    lua_pushboolean(L, settings.horizonLock); lua_setfield(L, -2, "horizon_lock");
    lua_pushnumber(L, settings.motionScale); lua_setfield(L, -2, "motion_scale");
    lua_pushnumber(L, settings.shakeScale); lua_setfield(L, -2, "shake_scale");
    lua_pushnumber(L, settings.bloomScale); lua_setfield(L, -2, "bloom_scale");
    lua_pushnumber(L, settings.maximumDepthOfFieldWeight); lua_setfield(L, -2, "maximum_dof_weight");
    return 1;
}

int l_camera_get(lua_State* L) {
    const auto viewport = static_cast<camera::CameraViewportId>(luaL_checkinteger(L, 1));
    const auto* frame = world_from_state(L).cameras().frame(viewport);
    if (!frame) { lua_pushnil(L); return 1; }
    lua_newtable(L);
    push_float3_table(L, frame->pose.position); lua_setfield(L, -2, "position");
    push_float3_table(L, frame->pose.target); lua_setfield(L, -2, "target");
    lua_pushnumber(L, frame->pose.lens.effective_vertical_field_of_view_radians() * camera::kRadiansToDegrees);
    lua_setfield(L, -2, "field_of_view_degrees");
    lua_pushnumber(L, world_from_state(L).cameras().sequence_time(viewport)); lua_setfield(L, -2, "sequence_time");
    lua_pushboolean(L, world_from_state(L).cameras().sequence_playing(viewport)); lua_setfield(L, -2, "sequence_playing");
    if (frame->activeShotId) { lua_pushinteger(L, static_cast<lua_Integer>(*frame->activeShotId)); lua_setfield(L, -2, "shot_id"); }
    lua_pushstring(L, frame->activeMarker.c_str()); lua_setfield(L, -2, "marker");
    if (const auto* director = world_from_state(L).cameras().director(viewport)) {
        const auto& telemetry = director->telemetry();
        lua_pushinteger(L, static_cast<lua_Integer>(telemetry.collisionCorrections)); lua_setfield(L, -2, "collision_corrections");
        lua_pushboolean(L, telemetry.shoulderSwapActive); lua_setfield(L, -2, "shoulder_swap_active");
        lua_pushboolean(L, telemetry.occluderFadeActive); lua_setfield(L, -2, "occluder_fade_active");
        lua_pushboolean(L, telemetry.volumeConstraintActive); lua_setfield(L, -2, "volume_constraint_active");
    }
    lua_newtable(L);
    for (std::size_t index = 0; index < frame->triggeredEvents.size(); ++index) {
        lua_newtable(L);
        lua_pushinteger(L, static_cast<lua_Integer>(frame->triggeredEvents[index].id)); lua_setfield(L, -2, "id");
        lua_pushstring(L, frame->triggeredEvents[index].name.c_str()); lua_setfield(L, -2, "name");
        lua_pushstring(L, frame->triggeredEvents[index].payload.c_str()); lua_setfield(L, -2, "payload");
        lua_rawseti(L, -2, static_cast<lua_Integer>(index + 1U));
    }
    lua_setfield(L, -2, "events");
    return 1;
}

int l_camera_save_runtime_state(lua_State* L) {
    const std::filesystem::path path = luaL_checkstring(L, 1);
    const std::filesystem::path temporary = path.string() + ".tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) { lua_pushboolean(L, 0); lua_pushstring(L, "could not open camera state output"); return 2; }
        output << world_from_state(L).cameras().serialize_state();
        if (!output.good()) { lua_pushboolean(L, 0); lua_pushstring(L, "could not write camera state"); return 2; }
    }
    std::error_code ec;
    std::filesystem::rename(temporary, path, ec);
    if (ec) { std::filesystem::remove(temporary); lua_pushboolean(L, 0); lua_pushstring(L, ec.message().c_str()); return 2; }
    lua_pushboolean(L, 1); return 1;
}

int l_camera_load_runtime_state(lua_State* L) {
    const std::filesystem::path path = luaL_checkstring(L, 1);
    std::ifstream input(path, std::ios::binary);
    if (!input) { lua_pushboolean(L, 0); lua_pushstring(L, "could not open camera state"); return 2; }
    std::ostringstream buffer; buffer << input.rdbuf(); std::string error;
    if (!world_from_state(L).cameras().restore_state(buffer.str(), &error)) {
        lua_pushboolean(L, 0); lua_pushstring(L, error.c_str()); return 2;
    }
    lua_pushboolean(L, 1); return 1;
}


// --- Save games: world.on_save / on_load, save_game / load_game -----------------------------

constexpr std::uint32_t kScriptStateMagic = 0x534C5644U;   // "DVLS"
constexpr std::uint32_t kScriptStateVersion =
    8U; // 2 environment/HUD/materials/timers; 3 fog; 4 fog height; 5 scene
        // lights and path budgets; 6 physical sky; 7 volumetric fog; 8 kinds of light and
        // eyes, only written when a script has changed them
constexpr int kScriptStateMaximumDepth = 32;
constexpr std::uint32_t kScriptStateMaximumEntries = 1U << 20U;
constexpr std::size_t kScriptStateMaximumBytes = 16U * 1024U * 1024U;

enum : std::uint8_t {
    kLuaNil = 0, kLuaFalse = 1, kLuaTrue = 2, kLuaInteger = 3, kLuaFloat = 4, kLuaString = 5, kLuaTable = 6
};

struct ScriptStateWriter {
    std::vector<std::byte> out;
    std::string error;
    void u8(std::uint8_t v) { out.push_back(static_cast<std::byte>(v)); }
    void u32(std::uint32_t v) { for (unsigned s = 0; s < 32U; s += 8U) u8(static_cast<std::uint8_t>(v >> s)); }
    void u64(std::uint64_t v) { for (unsigned s = 0; s < 64U; s += 8U) u8(static_cast<std::uint8_t>(v >> s)); }
    void bytes(const char* data, std::size_t size) {
        u32(static_cast<std::uint32_t>(size));
        const auto* begin = reinterpret_cast<const std::byte*>(data);
        out.insert(out.end(), begin, begin + size);
    }
    bool over_limit() {
        if (out.size() <= kScriptStateMaximumBytes) return false;
        if (error.empty()) error = "script state is over the " + std::to_string(kScriptStateMaximumBytes) + "-byte limit";
        return true;
    }
};

struct ScriptKey {
    int order{};              // 0 boolean, 1 number, 2 string
    bool boolean{};
    bool integer{};
    lua_Integer integerValue{};
    lua_Number numberValue{};
    std::string text;
};

bool script_key_less(const ScriptKey& a, const ScriptKey& b) {
    if (a.order != b.order) return a.order < b.order;
    if (a.order == 0) return a.boolean < b.boolean;
    if (a.order == 2) return a.text < b.text;
    const long double left = a.integer ? static_cast<long double>(a.integerValue) : static_cast<long double>(a.numberValue);
    const long double right = b.integer ? static_cast<long double>(b.integerValue) : static_cast<long double>(b.numberValue);
    if (left != right) return left < right;
    return a.integer && !b.integer;
}

std::string script_key_text(const ScriptKey& key) {
    if (key.order == 0) return key.boolean ? "[true]" : "[false]";
    if (key.order == 2) return "." + key.text;
    return "[" + (key.integer ? std::to_string(key.integerValue) : std::to_string(key.numberValue)) + "]";
}

void push_script_key(lua_State* L, const ScriptKey& key) {
    if (key.order == 0) lua_pushboolean(L, key.boolean ? 1 : 0);
    else if (key.order == 2) lua_pushlstring(L, key.text.data(), key.text.size());
    else if (key.integer) lua_pushinteger(L, key.integerValue);
    else lua_pushnumber(L, key.numberValue);
}

// Writes the value at absolute stack index `index`. Only raw access (no metamethods), so
// saving never runs script code.
bool write_script_value(lua_State* L, int index, ScriptStateWriter& w, int depth, std::vector<const void*>& active,
                        const std::string& where) {
    if (w.over_limit()) return false;
    switch (lua_type(L, index)) {
    case LUA_TNIL: w.u8(kLuaNil); return true;
    case LUA_TBOOLEAN: w.u8(lua_toboolean(L, index) ? kLuaTrue : kLuaFalse); return true;
    case LUA_TNUMBER:
        if (lua_isinteger(L, index)) {
            w.u8(kLuaInteger);
            w.u64(static_cast<std::uint64_t>(lua_tointeger(L, index)));
        } else {
            w.u8(kLuaFloat);
            w.u64(std::bit_cast<std::uint64_t>(static_cast<double>(lua_tonumber(L, index))));
        }
        return true;
    case LUA_TSTRING: {
        std::size_t size = 0U;
        const char* text = lua_tolstring(L, index, &size);
        w.u8(kLuaString);
        w.bytes(text, size);
        return !w.over_limit();
    }
    case LUA_TTABLE: break;
    default:
        w.error = where + ": cannot save a " + std::string(lua_typename(L, lua_type(L, index)));
        return false;
    }
    if (depth >= kScriptStateMaximumDepth) {
        w.error = where + ": tables are nested deeper than " + std::to_string(kScriptStateMaximumDepth) + " levels";
        return false;
    }
    const void* self = lua_topointer(L, index);
    if (std::find(active.begin(), active.end(), self) != active.end()) {
        w.error = where + ": the table contains itself (cycle)";
        return false;
    }
    if (!lua_checkstack(L, 8)) {
        w.error = where + ": Lua stack exhausted";
        return false;
    }
    std::vector<ScriptKey> keys;
    lua_pushnil(L);
    while (lua_next(L, index) != 0) {
        ScriptKey key;
        const int type = lua_type(L, -2);
        if (type == LUA_TBOOLEAN) {
            key.order = 0;
            key.boolean = lua_toboolean(L, -2) != 0;
        } else if (type == LUA_TNUMBER) {
            key.order = 1;
            key.integer = lua_isinteger(L, -2) != 0;
            if (key.integer) key.integerValue = lua_tointeger(L, -2);
            else key.numberValue = lua_tonumber(L, -2);
        } else if (type == LUA_TSTRING) {
            key.order = 2;
            std::size_t size = 0U;
            const char* text = lua_tolstring(L, -2, &size);   // a string key: no in-place conversion
            key.text.assign(text, size);
        } else {
            lua_pop(L, 2);
            w.error = where + ": cannot save a table key of type " + std::string(lua_typename(L, type));
            return false;
        }
        lua_pop(L, 1);
        keys.push_back(std::move(key));
        if (keys.size() > kScriptStateMaximumEntries) {
            lua_pop(L, 1);
            w.error = where + ": table has too many entries";
            return false;
        }
    }
    std::sort(keys.begin(), keys.end(), script_key_less);
    active.push_back(self);
    w.u8(kLuaTable);
    w.u32(static_cast<std::uint32_t>(keys.size()));
    for (const ScriptKey& key : keys) {
        push_script_key(L, key);
        if (!write_script_value(L, lua_gettop(L), w, depth + 1, active, where)) {   // keys are scalars
            lua_pop(L, 1);
            return false;
        }
        lua_rawget(L, index);
        const bool ok = write_script_value(L, lua_gettop(L), w, depth + 1, active, where + script_key_text(key));
        lua_pop(L, 1);
        if (!ok) return false;
    }
    active.pop_back();
    return !w.over_limit();
}

struct ScriptStateReader {
    std::span<const std::byte> bytes;
    std::size_t offset{};
    std::string error;
    bool need(std::size_t size) {
        if (bytes.size() - offset < size) {
            if (error.empty()) error = "script state is truncated";
            return false;
        }
        return true;
    }
    bool u8(std::uint8_t& v) { if (!need(1U)) return false; v = std::to_integer<std::uint8_t>(bytes[offset++]); return true; }
    bool u32(std::uint32_t& v) {
        if (!need(4U)) return false;
        v = 0U;
        for (unsigned i = 0; i < 4U; ++i) v |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + i])) << (8U * i);
        offset += 4U;
        return true;
    }
    bool u64(std::uint64_t& v) {
        if (!need(8U)) return false;
        v = 0U;
        for (unsigned i = 0; i < 8U; ++i) v |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(bytes[offset + i])) << (8U * i);
        offset += 8U;
        return true;
    }
    bool text(std::string& value) {
        std::uint32_t size{};
        if (!u32(size) || !need(size)) return false;
        value.assign(reinterpret_cast<const char*>(bytes.data() + offset), size);
        offset += size;
        return true;
    }
    bool bad(std::string message) { if (error.empty()) error = std::move(message); return false; }
};

// Reads one value. With L == nullptr it only validates; otherwise it pushes exactly one value
// (and leaves the stack as it was on failure, which the caller enforces with lua_settop).
bool read_script_value(lua_State* L, ScriptStateReader& r, int depth, bool asKey) {
    std::uint8_t tag{};
    if (!r.u8(tag)) return false;
    switch (tag) {
    case kLuaNil:
        if (asKey) return r.bad("script state has a nil table key");
        if (L) lua_pushnil(L);
        return true;
    case kLuaFalse: case kLuaTrue:
        if (L) lua_pushboolean(L, tag == kLuaTrue ? 1 : 0);
        return true;
    case kLuaInteger: {
        std::uint64_t raw{};
        if (!r.u64(raw)) return false;
        if (L) lua_pushinteger(L, static_cast<lua_Integer>(std::bit_cast<std::int64_t>(raw)));
        return true;
    }
    case kLuaFloat: {
        std::uint64_t raw{};
        if (!r.u64(raw)) return false;
        const double value = std::bit_cast<double>(raw);
        if (asKey && std::isnan(value)) return r.bad("script state has a NaN table key");
        if (L) lua_pushnumber(L, static_cast<lua_Number>(value));
        return true;
    }
    case kLuaString: {
        std::uint32_t size{};
        if (!r.u32(size) || !r.need(size)) return false;
        if (L) lua_pushlstring(L, reinterpret_cast<const char*>(r.bytes.data() + r.offset), size);
        r.offset += size;
        return true;
    }
    case kLuaTable: {
        if (asKey) return r.bad("script state has a table as a table key");
        if (depth >= kScriptStateMaximumDepth) return r.bad("script state tables are nested too deeply");
        std::uint32_t count{};
        if (!r.u32(count)) return false;
        if (count > kScriptStateMaximumEntries || count > (r.bytes.size() - r.offset) / 2U)
            return r.bad("script state table count is invalid");
        if (L) {
            if (!lua_checkstack(L, 8)) return r.bad("Lua stack exhausted");
            lua_createtable(L, 0, static_cast<int>(std::min<std::uint32_t>(count, 1024U)));
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            if (!read_script_value(L, r, depth + 1, true) || !read_script_value(L, r, depth + 1, false)) return false;
            if (L) lua_rawset(L, -3);
        }
        return true;
    }
    default:
        return r.bad("script state has an unknown value tag " + std::to_string(tag));
    }
}

struct ScriptStateNamedTimer {
    std::uint64_t id{};
    std::string handler;
    bool repeating{};
    std::size_t dataOffset{};
};

struct ScriptStateContents {
    std::uint32_t version{};
    std::vector<std::pair<std::string, double>> globals;
    std::vector<std::pair<std::string, Float4>> vectors;
    std::vector<std::pair<std::string, std::size_t>> tables;   // key -> offset of the value
    // Version 2:
    std::optional<RenderEnvironment> environment;
    std::string hudPrompt;
    std::vector<ui::ToolWheelEntry> hudTools;
    std::uint64_t hudSelected{};
    std::vector<MaterialRuntimeOverrideState> materials;
    std::vector<ScriptStateNamedTimer> namedTimers;
};

constexpr std::uint32_t kEnvironmentFloatCount = 30U;

void write_environment(ScriptStateWriter& w, const RenderEnvironment& e) {
    const float floats[kEnvironmentFloatCount] = {
        e.sunDirection.x, e.sunDirection.y, e.sunDirection.z, e.sunIntensity, e.sunColor.x, e.sunColor.y, e.sunColor.z,
        e.subsurfaceMaxDistanceMeters, e.skyColor.x, e.skyColor.y, e.skyColor.z, e.exposure, e.groundColor.x,
        e.groundColor.y, e.groundColor.z, e.globalTint.x, e.globalTint.y, e.globalTint.z, e.bloomThreshold,
        e.bloomIntensity, e.bloomRadius, e.globalIlluminationIntensity, e.globalIlluminationMaxDistanceMeters,
        e.shadowStrength, e.shadowSoftnessRadians, e.shadowMaxDistanceMeters, e.contactShadowDistanceMeters,
        e.shadowBiasMeters, e.ambientOcclusionMaxDistanceMeters,
        // Samples + 1, so the zero that older states wrote here reads as "not stored".
        std::bit_cast<float>(e.ambientOcclusionSamples + 1U)};
    for (const float value : floats) w.u32(std::bit_cast<std::uint32_t>(value));
    w.u32(static_cast<std::uint32_t>(e.tonemapOperator));
    w.u32(static_cast<std::uint32_t>(e.globalIlluminationMode));
    w.u32(e.globalIlluminationSamples);
    w.u32(static_cast<std::uint32_t>(e.shadowMode));
    w.u32(e.shadowSamples);
}

bool read_environment(ScriptStateReader& r, RenderEnvironment& e) {
    std::uint32_t raw[kEnvironmentFloatCount]{};
    for (std::uint32_t& value : raw) if (!r.u32(value)) return false;
    float f[kEnvironmentFloatCount]{};
    for (std::uint32_t i = 0; i < kEnvironmentFloatCount; ++i) f[i] = std::bit_cast<float>(raw[i]);
    std::size_t i = 0;
    e.sunDirection = {f[i], f[i + 1], f[i + 2]}; i += 3;
    e.sunIntensity = f[i++];
    e.sunColor = {f[i], f[i + 1], f[i + 2]}; i += 3;
    e.subsurfaceMaxDistanceMeters = f[i++];
    e.skyColor = {f[i], f[i + 1], f[i + 2]}; i += 3;
    e.exposure = f[i++];
    e.groundColor = {f[i], f[i + 1], f[i + 2]}; i += 3;
    e.globalTint = {f[i], f[i + 1], f[i + 2]}; i += 3;
    e.bloomThreshold = f[i++]; e.bloomIntensity = f[i++]; e.bloomRadius = f[i++];
    e.globalIlluminationIntensity = f[i++]; e.globalIlluminationMaxDistanceMeters = f[i++];
    e.shadowStrength = f[i++]; e.shadowSoftnessRadians = f[i++]; e.shadowMaxDistanceMeters = f[i++];
    e.contactShadowDistanceMeters = f[i++]; e.shadowBiasMeters = f[i++];
    // Older states wrote zeros in these two slots (the samples slot is stored + 1, so never
    // zero once written): keep the defaults then.
    if (raw[i + 1U] != 0U) {
        e.ambientOcclusionMaxDistanceMeters = f[i];
        e.ambientOcclusionSamples = raw[i + 1U] - 1U;
    }
    i += 2U;
    std::uint32_t tonemap{}, gi{}, shadow{};
    if (!(r.u32(tonemap) && r.u32(gi) && r.u32(e.globalIlluminationSamples) && r.u32(shadow) && r.u32(e.shadowSamples)))
        return false;
    if (tonemap > static_cast<std::uint32_t>(TonemapOperator::PBRNeutral) || gi > 3U || shadow > 4U) return r.bad("script state has an invalid environment mode");
    e.tonemapOperator = static_cast<TonemapOperator>(tonemap);
    e.globalIlluminationMode = static_cast<GlobalIlluminationMode>(gi);
    e.shadowMode = static_cast<ShadowMode>(shadow);
    return true;
}

// Version 4: fog height falloff after the version 3 fog block. Version 3 states load with
// the falloff at its default (0 = uniform fog), exactly what they rendered when written.
void write_environment_fog_height(ScriptStateWriter& w, const RenderEnvironment& e) {
    for (const float value : {e.fogHeightFalloffPerMeter, e.fogBaseHeightMeters})
        w.u32(std::bit_cast<std::uint32_t>(value));
}

bool read_environment_fog_height(ScriptStateReader& r, RenderEnvironment& e) {
    std::uint32_t raw[2]{};
    for (std::uint32_t& value : raw) if (!r.u32(value)) return false;
    e.fogHeightFalloffPerMeter = std::bit_cast<float>(raw[0]);
    e.fogBaseHeightMeters = std::bit_cast<float>(raw[1]);
    return true;
}

// Version 3: distance fog after the environment block.
void write_environment_fog(ScriptStateWriter& w, const RenderEnvironment& e) {
    for (const float value : {e.fogDensityPerMeter, e.fogStartMeters, e.fogColor.x, e.fogColor.y, e.fogColor.z})
        w.u32(std::bit_cast<std::uint32_t>(value));
}

bool read_environment_fog(ScriptStateReader& r, RenderEnvironment& e) {
    std::uint32_t raw[5]{};
    for (std::uint32_t& value : raw) if (!r.u32(value)) return false;
    e.fogDensityPerMeter = std::bit_cast<float>(raw[0]);
    e.fogStartMeters = std::bit_cast<float>(raw[1]);
    e.fogColor = {std::bit_cast<float>(raw[2]), std::bit_cast<float>(raw[3]), std::bit_cast<float>(raw[4])};
    return true;
}

// Version 6: the sky mode and the atmosphere after the scene lighting.
void write_environment_sky(ScriptStateWriter& w, const RenderEnvironment& e) {
    w.u32(static_cast<std::uint32_t>(e.skyMode));
    for (const float value : {e.atmosphereRayleighScale, e.atmosphereMieScale, e.atmosphereOzoneScale, e.atmosphereMieAnisotropy,
                              e.atmosphereGroundAlbedo, e.observerAltitudeMeters, e.aerialPerspectiveScale, e.sunDisc})
        w.u32(std::bit_cast<std::uint32_t>(value));
}

bool read_environment_sky(ScriptStateReader& r, RenderEnvironment& e) {
    std::uint32_t mode{};
    std::uint32_t raw[8]{};
    if (!r.u32(mode)) return false;
    for (std::uint32_t& value : raw) if (!r.u32(value)) return false;
    if (mode > 1U) return r.bad("script state has an invalid sky mode");
    e.skyMode = static_cast<SkyMode>(mode);
    float* fields[8] = {&e.atmosphereRayleighScale, &e.atmosphereMieScale, &e.atmosphereOzoneScale, &e.atmosphereMieAnisotropy,
                        &e.atmosphereGroundAlbedo, &e.observerAltitudeMeters, &e.aerialPerspectiveScale, &e.sunDisc};
    for (int i = 0; i < 8; ++i) *fields[i] = std::bit_cast<float>(raw[i]);
    return true;
}

// Version 7: volumetric fog after the sky.
void write_environment_volumetric_fog(ScriptStateWriter& w, const RenderEnvironment& e) {
    for (const float value : {e.volumetricFogDensityPerMeter, e.volumetricFogHeightFalloffPerMeter, e.volumetricFogBaseHeightMeters,
                              e.volumetricFogAlbedo.x, e.volumetricFogAlbedo.y, e.volumetricFogAlbedo.z, e.volumetricFogAnisotropy,
                              e.volumetricFogMaxDistanceMeters})
        w.u32(std::bit_cast<std::uint32_t>(value));
    w.u32(e.volumetricFogSamples);
}

bool read_environment_volumetric_fog(ScriptStateReader& r, RenderEnvironment& e) {
    std::uint32_t raw[8]{};
    for (std::uint32_t& value : raw) if (!r.u32(value)) return false;
    if (!r.u32(e.volumetricFogSamples)) return false;
    float* fields[8] = {&e.volumetricFogDensityPerMeter, &e.volumetricFogHeightFalloffPerMeter, &e.volumetricFogBaseHeightMeters,
                        &e.volumetricFogAlbedo.x, &e.volumetricFogAlbedo.y, &e.volumetricFogAlbedo.z, &e.volumetricFogAnisotropy,
                        &e.volumetricFogMaxDistanceMeters};
    for (int i = 0; i < 8; ++i) *fields[i] = std::bit_cast<float>(raw[i]);
    return true;
}

// Version 8: which light shines and who looks.
struct SavedLights { std::array<std::uint32_t, 10> choices{}; std::array<float, 18> places{}; std::vector<float> dials; bool operator==(const SavedLights&) const = default; };
SavedLights lights_of(RenderEnvironment e) {
    SavedLights s; const auto& l = e.lamp; const auto& b = e.blackLight;
    s.choices = {static_cast<std::uint32_t>(e.lightKind), static_cast<std::uint32_t>(e.vision.sight), l.atEye ? 1U : 0U, b.atEye ? 1U : 0U, static_cast<std::uint32_t>(e.shadowFilter), e.shadowTaps, 0U, 0U, 0U, (e.shadowMaps ? 1U : 0U) | (e.virtualShadows ? 2U : 0U) | (e.stencilShadows ? 4U : 0U) | (e.rayTracedShadows ? 8U : 0U) | (e.shadowRays & 0xFFU) << 8U | (e.weather.sky & 0xFFU) << 16U | (e.studioLamps ? 1U << 24U : 0U) | (e.jewelLamps ? 1U << 25U : 0U) | (e.lightBox ? 1U << 26U : 0U)};
    s.places = {l.place.x, l.place.y, l.place.z, l.beside.x, l.beside.y, l.beside.z, b.place.x, b.place.y, b.place.z};
    for (std::size_t i = 0; i < e.moreLamps.size(); ++i) { const auto& m = e.moreLamps[i]; s.choices[6U + i] = static_cast<std::uint32_t>(m.kind); s.places[9U + 3U * i] = m.lamp.place.x; s.places[10U + 3U * i] = m.lamp.place.y; s.places[11U + 3U * i] = m.lamp.place.z; }
    for (const auto& [name, dial] : light_dials(e)) s.dials.push_back(*dial);
    return s;
}

void write_environment_lights(ScriptStateWriter& w, const SavedLights& s) {
    for (const std::uint32_t c : s.choices) w.u32(c);
    for (const float v : s.places) w.u32(std::bit_cast<std::uint32_t>(v));
    w.u32(static_cast<std::uint32_t>(s.dials.size()));
    for (const float v : s.dials) w.u32(std::bit_cast<std::uint32_t>(v));
}

bool read_environment_lights(ScriptStateReader& r, RenderEnvironment& e) {
    std::uint32_t kind{}, sight{}, lampAtEye{}, blackAtEye{}, filter{}, taps{}, raw{}, count{};
    if (!r.u32(kind) || !r.u32(sight) || !r.u32(lampAtEye) || !r.u32(blackAtEye) || !r.u32(filter) || !r.u32(taps)) return false;
    for (auto& m : e.moreLamps) { std::uint32_t other{}; if (!r.u32(other)) return false; m.kind = static_cast<RenderEnvironment::LightKind>(other); m.lamp.atEye = false; }
    std::uint32_t maps{}; if (!r.u32(maps)) return false;
    e.shadowMaps = (maps & 1U) != 0U; e.virtualShadows = (maps & 2U) != 0U; e.stencilShadows = (maps & 4U) != 0U; e.rayTracedShadows = (maps & 8U) != 0U; if (const std::uint32_t rays = (maps >> 8U) & 0xFFU; rays != 0U) e.shadowRays = std::min(rays, 64U); e.weather.sky = (maps >> 16U) & 0xFFU; e.studioLamps = (maps >> 24U & 1U) != 0U; e.jewelLamps = (maps >> 25U & 1U) != 0U; e.lightBox = (maps >> 26U & 1U) != 0U;
    if (kind > static_cast<std::uint32_t>(RenderEnvironment::LightKind::Infrared) || sight > static_cast<std::uint32_t>(RenderEnvironment::Sight::HeatRainbow)) return r.bad("script state has an invalid light or sight");
    e.lightKind = static_cast<RenderEnvironment::LightKind>(kind); e.vision.sight = static_cast<RenderEnvironment::Sight>(sight); e.lamp.atEye = lampAtEye != 0U; e.blackLight.atEye = blackAtEye != 0U; e.shadowFilter = static_cast<RenderEnvironment::ShadowFilter>(filter); e.shadowTaps = taps;
    for (Float3* place : {&e.lamp.place, &e.lamp.beside, &e.blackLight.place, &e.moreLamps[0].lamp.place, &e.moreLamps[1].lamp.place, &e.moreLamps[2].lamp.place}) for (float* v : {&place->x, &place->y, &place->z}) { if (!r.u32(raw)) return false; *v = std::bit_cast<float>(raw); }
    const auto dials = light_dials(e);
    if (!r.u32(count)) return false;
    if (count > dials.size()) return r.bad("script state has light dials this version does not know");
    for (std::uint32_t i = 0; i < count; ++i) { if (!r.u32(raw)) return false; *dials[i].second = std::bit_cast<float>(raw); }
    std::string problem; if (!e.validate(&problem)) return r.bad("script state: " + problem);
    return true;
}

bool parse_script_state(std::span<const std::byte> bytes, ScriptStateContents& contents, std::string* error) {
    ScriptStateReader r{bytes, 0U, {}};
    const auto failWith = [&]() {
        if (error) *error = r.error.empty() ? std::string("script state is malformed") : r.error;
        return false;
    };
    std::uint32_t magic{}, version{}, count{};
    if (!r.u32(magic) || !r.u32(version)) return failWith();
    if (magic != kScriptStateMagic) return r.bad("not a DVE script state blob"), failWith();
    if (version < 1U || version > kScriptStateVersion) return r.bad("unsupported script state version " + std::to_string(version)), failWith();
    contents.version = version;
    if (!r.u32(count) || count > kScriptStateMaximumEntries) return r.bad("invalid global count"), failWith();
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string key;
        std::uint64_t raw{};
        if (!r.text(key) || !r.u64(raw)) return failWith();
        contents.globals.emplace_back(std::move(key), std::bit_cast<double>(raw));
    }
    if (!r.u32(count) || count > kScriptStateMaximumEntries) return r.bad("invalid vector global count"), failWith();
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string key;
        std::uint32_t raw[4]{};
        if (!r.text(key) || !r.u32(raw[0]) || !r.u32(raw[1]) || !r.u32(raw[2]) || !r.u32(raw[3])) return failWith();
        contents.vectors.emplace_back(std::move(key), Float4{std::bit_cast<float>(raw[0]), std::bit_cast<float>(raw[1]),
                                                             std::bit_cast<float>(raw[2]), std::bit_cast<float>(raw[3])});
    }
    if (!r.u32(count) || count > kScriptStateMaximumEntries) return r.bad("invalid handler count"), failWith();
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string key;
        if (!r.text(key)) return failWith();
        const std::size_t offset = r.offset;
        if (!read_script_value(nullptr, r, 0, false)) return failWith();
        contents.tables.emplace_back(std::move(key), offset);
    }
    if (version >= 2U) {
        RenderEnvironment environment;
        if (!read_environment(r, environment)) return failWith();
        if (version >= 3U && !read_environment_fog(r, environment)) return failWith();
        if (version >= 4U && !read_environment_fog_height(r, environment)) return failWith();
        if (version >= 5U) {
          std::string extension;
          if (!r.text(extension) ||
              !decode_scene_lighting(extension, environment))
            return r.bad("invalid scene lighting in script state"), failWith();
        }
        if (version >= 6U && !read_environment_sky(r, environment)) return failWith();
        if (version >= 7U && !read_environment_volumetric_fog(r, environment)) return failWith();
        if (version >= 8U && !read_environment_lights(r, environment)) return failWith();
        contents.environment = environment;
        if (!r.text(contents.hudPrompt) || !r.u32(count) || count > kScriptStateMaximumEntries) return r.bad("invalid HUD state"), failWith();
        for (std::uint32_t i = 0; i < count; ++i) {
            ui::ToolWheelEntry tool;
            std::uint8_t enabled{};
            if (!r.text(tool.id) || !r.text(tool.label) || !r.u8(enabled) || enabled > 1U) return r.bad("invalid HUD tool"), failWith();
            tool.enabled = enabled != 0U;
            contents.hudTools.push_back(std::move(tool));
        }
        if (!r.u64(contents.hudSelected)) return failWith();
        if (!r.u32(count) || count > kScriptStateMaximumEntries) return r.bad("invalid material override count"), failWith();
        for (std::uint32_t i = 0; i < count; ++i) {
            MaterialRuntimeOverrideState material;
            std::uint32_t id{}, entries{};
            if (!r.u32(id) || id > 255U || !r.u32(entries) || entries > kScriptStateMaximumEntries) return r.bad("invalid material override"), failWith();
            material.materialId = static_cast<MaterialId>(id);
            for (std::uint32_t j = 0; j < entries; ++j) {
                std::string name;
                std::uint32_t raw{};
                if (!r.text(name) || !r.u32(raw)) return failWith();
                material.scalars.emplace_back(std::move(name), std::bit_cast<float>(raw));
            }
            if (!r.u32(entries) || entries > kScriptStateMaximumEntries) return r.bad("invalid material override"), failWith();
            for (std::uint32_t j = 0; j < entries; ++j) {
                std::string name;
                std::uint32_t raw[4]{};
                if (!r.text(name) || !r.u32(raw[0]) || !r.u32(raw[1]) || !r.u32(raw[2]) || !r.u32(raw[3])) return failWith();
                material.vectors.emplace_back(std::move(name), Float4{std::bit_cast<float>(raw[0]), std::bit_cast<float>(raw[1]),
                                                                      std::bit_cast<float>(raw[2]), std::bit_cast<float>(raw[3])});
            }
            if (!r.u32(entries) || entries > kScriptStateMaximumEntries) return r.bad("invalid material override"), failWith();
            for (std::uint32_t j = 0; j < entries; ++j) {
                std::uint32_t layer{}, raw{};
                if (!r.u32(layer) || !r.u32(raw)) return failWith();
                material.layerWeights.emplace_back(layer, std::bit_cast<float>(raw));
            }
            contents.materials.push_back(std::move(material));
        }
        if (!r.u32(count) || count > kScriptStateMaximumEntries) return r.bad("invalid named timer count"), failWith();
        for (std::uint32_t i = 0; i < count; ++i) {
            ScriptStateNamedTimer timer;
            std::uint8_t repeating{};
            if (!r.u64(timer.id) || !r.text(timer.handler) || !r.u8(repeating) || repeating > 1U) return r.bad("invalid named timer"), failWith();
            timer.repeating = repeating != 0U;
            timer.dataOffset = r.offset;
            if (!read_script_value(nullptr, r, 0, false)) return failWith();
            contents.namedTimers.push_back(std::move(timer));
        }
    }
    if (r.offset != bytes.size()) return r.bad("script state has trailing bytes"), failWith();
    return true;
}

// Applies a world.set_global value the way l_set_global does (MPC mirror included).
void restore_script_global(GameScriptHost::Impl* impl, const std::string& key, double value) {
    const bool feedsMaterials = impl->materials.parameter_collection().scalar_slot(key).has_value() ||
                                impl->materials.uses_global_scalar(key);
    if (feedsMaterials) (void)impl->materials.set_global_scalar(key, static_cast<float>(value), nullptr);
    impl->globals[key] = value;
}

void restore_script_vector(GameScriptHost::Impl* impl, const std::string& key, Float4 value) {
    (void)impl->materials.set_global_vector(key, value, nullptr);
    impl->globalVectors[key] = value;
}

int register_save_handler(lua_State* L, bool save) {
    const bool keyed = lua_type(L, 1) == LUA_TSTRING;
    const int functionIndex = keyed ? 2 : 1;
    luaL_checktype(L, functionIndex, LUA_TFUNCTION);
    const char* key = keyed ? lua_tostring(L, 1) : "main";
    lua_pushvalue(L, functionIndex);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    GameScriptHost::Impl* impl = impl_from_state(L);
    auto& refs = save ? impl->saveRefs : impl->loadRefs;
    if (const auto it = refs.find(std::string_view(key)); it != refs.end()) {
        luaL_unref(L, LUA_REGISTRYINDEX, it->second);
        it->second = ref;
    } else {
        refs.emplace(key, ref);
    }
    return 0;
}

int l_on_save(lua_State* L) { return register_save_handler(L, true); }
int l_on_load(lua_State* L) { return register_save_handler(L, false); }

int script_save_request(lua_State* L, ScriptSaveRequest kind) {
    const char* slotText = luaL_optstring(L, 1, "quicksave");
    GameScriptHost::Impl* impl = impl_from_state(L);
    bool ok = false;
    std::string message;
    {
        const std::string slot(slotText);
        if (impl->saveRequests) ok = impl->saveRequests(kind, slot, &message);
        else message = "saving is not available in this host";
    }
    if (kind == ScriptSaveRequest::Exists) {
        lua_pushboolean(L, ok ? 1 : 0);
        return 1;
    }
    if (ok) {
        lua_pushboolean(L, 1);
        return 1;
    }
    lua_pushnil(L);
    lua_pushlstring(L, message.data(), message.size());
    return 2;
}

int l_save_game(lua_State* L) { return script_save_request(L, ScriptSaveRequest::Save); }
int l_load_game(lua_State* L) { return script_save_request(L, ScriptSaveRequest::Load); }
int l_save_exists(lua_State* L) { return script_save_request(L, ScriptSaveRequest::Exists); }

// --- Display, sound, levels (docs/GAME_SCRIPT_HUD_SOUND_LEVELS.md) ---------------------------------------------------
#if defined(_MSC_VER)
#define DVE_APART __declspec(noinline)   // never part of the function that raises the error, see load_file
#else
#define DVE_APART __attribute__((noinline))
#endif
// Tables are read into plain values first, so that luaL_error never jumps over a string that has to be freed: each reader
// returns false with the message pushed, and only the bound function itself raises.
constexpr std::size_t kMaximumSoundCommands = 1024U;

struct OptionReader {
    lua_State* L; int table; std::string problem;
    void number(const char* key, float& to) {
        lua_getfield(L, table, key);
        if (lua_isnumber(L, -1)) { const auto v = static_cast<float>(lua_tonumber(L, -1)); if (std::isfinite(v)) to = v; else if (problem.empty()) problem = std::string(key) + " is not finite"; }
        else if (!lua_isnil(L, -1) && problem.empty()) problem = std::string(key) + " must be a number";
        lua_pop(L, 1);
    }
    [[nodiscard]] bool has(const char* key) { lua_getfield(L, table, key); const bool is = !lua_isnil(L, -1); lua_pop(L, 1); return is; }
    void text(const char* key, std::string& to) {
        lua_getfield(L, table, key);
        if (lua_type(L, -1) == LUA_TSTRING || lua_type(L, -1) == LUA_TNUMBER) { std::size_t n = 0U; const char* s = lua_tolstring(L, -1, &n); to.assign(s, n); }
        else if (!lua_isnil(L, -1) && problem.empty()) problem = std::string(key) + " must be text";
        lua_pop(L, 1);
    }
    // {r,g,b[,a]} of what is seen (0..1), or "#rrggbb" / "#rrggbbaa"
    [[nodiscard]] bool color(const char* key, ui::HudColor& to) {
        lua_getfield(L, table, key); bool found = false;
        if (lua_istable(L, -1)) {
            std::array<float, 4> c{1.0F, 1.0F, 1.0F, 1.0F}; found = true;
            for (int i = 0; i < 4; ++i) { lua_rawgeti(L, -1, i + 1); if (lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1))) c[static_cast<std::size_t>(i)] = static_cast<float>(lua_tonumber(L, -1)); else if (i < 3 || lua_isnumber(L, -1)) found = false; lua_pop(L, 1); }
            if (found) to = {c[0], c[1], c[2], c[3]};
        } else if (lua_type(L, -1) == LUA_TSTRING) {
            const std::string_view s = lua_tostring(L, -1); found = (s.size() == 7U || s.size() == 9U) && s[0] == '#'; std::array<float, 4> c{0.0F, 0.0F, 0.0F, 1.0F};
            for (std::size_t i = 1; found && i < s.size(); ++i) {
                const char h = s[i]; const int v = h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : -1; if (v < 0) { found = false; break; }
                float& to4 = c[(i - 1U) / 2U]; to4 = i % 2U == 1U ? static_cast<float>(v * 16) : (to4 + static_cast<float>(v)) / 255.0F;
            }
            if (found) to = {c[0], c[1], c[2], c[3]};
        } else if (lua_isnil(L, -1)) { lua_pop(L, 1); return false; }
        if (!found && problem.empty()) problem = std::string(key) + " must be {r,g,b[,a]} or \"#rrggbb\"";
        lua_pop(L, 1); return found;
    }
};

// Pushes an error message and returns false, or puts the element on the canvas. A name that is there already keeps what the
// table does not mention.
DVE_APART bool set_hud_element(lua_State* L, ui::HudKind kind) {
    auto* impl = impl_from_state(L); const std::string id = lua_tostring(L, 1);
    ui::HudElement e; e.kind = kind; if (const auto* old = impl->canvas.find(id); old != nullptr && old->kind == kind) e = *old;
    OptionReader r{L, 2, {}};
    std::string anchor; r.text("anchor", anchor);
    if (!anchor.empty()) { if (const auto a = ui::find_hud_anchor(anchor)) e.anchor = *a; else r.problem = "no anchor '" + anchor + "'"; }
    r.number("x", e.x); r.number("y", e.y); r.number("width", e.width); r.number("height", e.height); r.text("text", e.text); r.text("font", e.font);
    r.number("size", e.size); r.number("spacing", e.spacing); r.number("weight", e.weight); r.number("value", e.value); r.number("border", e.border); r.number("shadow", e.shadow); r.number("radius", e.radius); r.number("opacity", e.opacity);
    float layer = static_cast<float>(e.layer); r.number("layer", layer); e.layer = static_cast<int>(std::clamp(layer, -10000.0F, 10000.0F));
    (void)r.color("color", e.color); (void)r.color("back", e.back); (void)r.color("border_color", e.borderColor); (void)r.color("shadow_color", e.shadowColor);
    if (ui::HudColor second; r.color("color2", second)) e.color2 = second;
    std::string error = std::move(r.problem); const bool ok = error.empty() && impl->canvas.set(id, std::move(e), &error);
    if (!ok) lua_pushlstring(L, error.data(), error.size());
    return ok;
}
int hud_element(lua_State* L, ui::HudKind kind) {
    (void)luaL_checkstring(L, 1); luaL_checktype(L, 2, LUA_TTABLE); lua_settop(L, 2);
    if (!set_hud_element(L, kind)) return luaL_error(L, "display: %s", lua_tostring(L, -1));
    return 0;
}
int l_hud_caption(lua_State* L) {
    auto* host=impl_from_state(L);
    const char* id=luaL_checkstring(L,1);
    if(!host->subtitlesEnabled) {
        (void)host->canvas.remove(id);
        return 0;
    }
    return hud_element(L,ui::HudKind::Text);
}
int l_hud_text(lua_State* L) { return hud_element(L, ui::HudKind::Text); }
int l_hud_bar(lua_State* L) { return hud_element(L, ui::HudKind::Bar); }
int l_hud_panel(lua_State* L) { return hud_element(L, ui::HudKind::Panel); }
int l_hud_remove(lua_State* L) { lua_pushboolean(L, impl_from_state(L)->canvas.remove(luaL_checkstring(L, 1)) ? 1 : 0); return 1; }
int l_hud_clear(lua_State* L) { impl_from_state(L)->canvas.clear(); return 0; }
int l_hud_font(lua_State* L) {
    const char* name = luaL_checkstring(L, 1); const char* path = luaL_checkstring(L, 2); auto& fonts = impl_from_state(L)->fonts;
    for (auto& font : fonts) if (font.first == name) { font.second = path; return 0; } // the same name again replaces it
    if (fonts.size() >= 16U) return luaL_error(L, "too many fonts");
    fonts.emplace_back(name, path); return 0;
}

// Reads the options at stack index 2, if there are any. False: message pushed.
bool read_sound_options(lua_State* L, ScriptSoundCommand& c) {
    if (lua_isnoneornil(L, 2)) return true;
    OptionReader r{L, 2, {}};
    if (r.has("volume")) { float v = 1.0F; r.number("volume", v); c.volume = std::clamp(v, 0.0F, 8.0F); }
    r.number("pitch", c.pitch); r.number("strength", c.strength); r.number("delay", c.delay); r.text("bus", c.bus);
    r.number("to", c.toHertz); r.number("seconds", c.seconds); r.number("bell", c.bell);
    lua_getfield(L, 2, "position");
    if (lua_istable(L, -1)) { Float3 p{}; OptionReader at{L, lua_gettop(L), {}}; at.number("x", p.x); at.number("y", p.y); at.number("z", p.z); if (r.problem.empty()) r.problem = at.problem; c.position = p; }
    lua_pop(L, 1); lua_getfield(L, 2, "dials");
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (lua_next(L, -2) != 0) {
            if (lua_type(L, -2) == LUA_TSTRING && lua_isnumber(L, -1) && std::isfinite(lua_tonumber(L, -1))) c.dials.emplace_back(lua_tostring(L, -2), static_cast<float>(lua_tonumber(L, -1)));
            else if (r.problem.empty()) r.problem = "dials must be a table of numbers by name";
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    if (!r.problem.empty()) { lua_pushlstring(L, r.problem.data(), r.problem.size()); return false; }
    c.pitch = std::clamp(c.pitch, 0.05F, 20.0F); c.strength = std::clamp(c.strength, 0.0F, 4.0F); c.delay = std::clamp(c.delay, 0.0F, 60.0F); c.seconds = std::clamp(c.seconds, 0.02F, 10.0F); c.bell = std::clamp(c.bell, 0.0F, 2.0F);
    return true;
}
// Pushes the number of a new sound, or nothing and false with a message.
DVE_APART bool begin_sound(lua_State* L, ScriptSoundCommand::Kind kind) {
    auto* impl = impl_from_state(L); ScriptSoundCommand c; c.kind = kind; bool ok = true;
    if (kind == ScriptSoundCommand::Kind::Tone) { const float hertz = static_cast<float>(lua_tonumber(L, 1)); c.hertz = c.toHertz = std::clamp(std::isfinite(hertz) ? hertz : 440.0F, 10.0F, 16000.0F); }
    else c.name = lua_tostring(L, 1);
    ok = read_sound_options(L, c); if (!ok) return false;
    c.toHertz = std::clamp(c.toHertz, 10.0F, 16000.0F); c.sound = impl->nextSound++;
    lua_pushinteger(L, static_cast<lua_Integer>(c.sound));
    if (impl->sounds.size() < kMaximumSoundCommands) impl->sounds.push_back(std::move(c));
    return true;
}
int l_play_sound(lua_State* L) {
    (void)luaL_checkstring(L, 1); if (!lua_isnoneornil(L, 2)) luaL_checktype(L, 2, LUA_TTABLE);
    return begin_sound(L, ScriptSoundCommand::Kind::Play) ? 1 : luaL_error(L, "sound: %s", lua_tostring(L, -1));
}
int l_play_tone(lua_State* L) {
    (void)luaL_checknumber(L, 1); if (!lua_isnoneornil(L, 2)) luaL_checktype(L, 2, LUA_TTABLE);
    return begin_sound(L, ScriptSoundCommand::Kind::Tone) ? 1 : luaL_error(L, "tone: %s", lua_tostring(L, -1));
}
DVE_APART bool change_sound(lua_State* L) {
    auto* impl = impl_from_state(L); ScriptSoundCommand c; c.kind = ScriptSoundCommand::Kind::Change; c.sound = static_cast<std::uint64_t>(lua_tointeger(L, 1));
    if (!read_sound_options(L, c)) return false;
    if (impl->sounds.size() < kMaximumSoundCommands) impl->sounds.push_back(std::move(c));
    return true;
}
int l_set_sound(lua_State* L) {
    (void)luaL_checkinteger(L, 1); luaL_checktype(L, 2, LUA_TTABLE);
    return change_sound(L) ? 0 : luaL_error(L, "sound: %s", lua_tostring(L, -1));
}
void push_sound(lua_State* L, ScriptSoundCommand::Kind kind, std::uint64_t sound, float amount, const char* name = "") {
    if (!std::isfinite(amount)) amount = kind == ScriptSoundCommand::Kind::Bus ? 1.0F : kind == ScriptSoundCommand::Kind::Strike ? 1.0F : 0.05F;
    auto* impl = impl_from_state(L); if (impl->sounds.size() >= kMaximumSoundCommands) return;
    ScriptSoundCommand c; c.kind = kind; c.sound = sound; c.name = name; c.strength = std::clamp(amount, 0.0F, 4.0F); c.fade = std::clamp(amount, 0.0F, 30.0F); c.volume = c.strength; impl->sounds.push_back(std::move(c));
}
int l_strike_sound(lua_State* L) { push_sound(L, ScriptSoundCommand::Kind::Strike, static_cast<std::uint64_t>(luaL_checkinteger(L, 1)), static_cast<float>(luaL_optnumber(L, 2, 1.0))); return 0; }
int l_stop_sound(lua_State* L) { push_sound(L, ScriptSoundCommand::Kind::Stop, static_cast<std::uint64_t>(luaL_checkinteger(L, 1)), static_cast<float>(luaL_optnumber(L, 2, 0.05))); return 0; }
int l_stop_sounds(lua_State* L) { push_sound(L, ScriptSoundCommand::Kind::StopAll, 0U, static_cast<float>(luaL_optnumber(L, 1, 0.05))); return 0; }
int l_set_volume(lua_State* L) { const char* bus = luaL_checkstring(L, 1); push_sound(L, ScriptSoundCommand::Kind::Bus, 0U, static_cast<float>(luaL_checknumber(L, 2)), bus); return 0; }

// 1: true pushed, 2: nil and a message pushed.
int answer(lua_State* L, bool ok, const std::string& message) {
    if (ok) { lua_pushboolean(L, 1); return 1; }
    lua_pushnil(L); lua_pushlstring(L, message.data(), message.size()); return 2;
}
bool value_bytes(lua_State* L, int index, std::vector<std::byte>& out, std::string& error) {
    ScriptStateWriter w; std::vector<const void*> active; lua_pushvalue(L, index);
    const bool ok = write_script_value(L, lua_gettop(L), w, 0, active, "value"); lua_settop(L, index); error = w.error; out = std::move(w.out); return ok;
}
int l_load_level(lua_State* L) {
    (void)luaL_checkstring(L, 1); lua_settop(L, 2); auto* impl = impl_from_state(L);
    std::string error; std::vector<std::byte> data; bool ok = value_bytes(L, 2, data, error);
    if (ok) { ok = false; if (impl->levelRequests) ok = impl->levelRequests(lua_tostring(L, 1), std::move(data), &error); else error = "this host has one level only"; }
    return answer(L, ok, error);
}
int l_level_name(lua_State* L) { const auto& n = impl_from_state(L)->level; lua_pushlstring(L, n.data(), n.size()); return 1; }
int push_bytes(lua_State* L, std::span<const std::byte> bytes) {
    if (bytes.empty()) { lua_pushnil(L); return 1; }
    ScriptStateReader r{bytes, 0U, {}}; const int top = lua_gettop(L);
    if (!read_script_value(L, r, 0, false)) { lua_settop(L, top); lua_pushnil(L); }
    return 1;
}
int l_level_data(lua_State* L) { return push_bytes(L, impl_from_state(L)->levelData); }
int l_store_data(lua_State* L) {
    (void)luaL_checkstring(L, 1); luaL_checkany(L, 2); lua_settop(L, 2); auto* impl = impl_from_state(L);
    std::string error; std::vector<std::byte> data; bool ok = value_bytes(L, 2, data, error);
    if (ok) { ok = false; if (impl->dataStore) ok = impl->dataStore(lua_tostring(L, 1), &data, nullptr, &error); else error = "this host keeps nothing"; }
    return answer(L, ok, error);
}
int l_stored_data(lua_State* L) {
    (void)luaL_checkstring(L, 1); auto* impl = impl_from_state(L); std::string error; std::vector<std::byte> data;
    if (!impl->dataStore || !impl->dataStore(lua_tostring(L, 1), nullptr, &data, &error)) return answer(L, false, error.empty() ? "this host keeps nothing" : error);
    ScriptStateReader check{data, 0U, {}}; if (!data.empty() && !read_script_value(nullptr, check, 0, false)) return answer(L, false, "the stored data is damaged");
    return push_bytes(L, data);
}
// --- Voxel shapes made by scripts ---------------------------------------------------------------------------------------
// The number of colour channels etc. is read with OptionReader, so nothing here raises while C++ values are alive.
bool read_voxel_material(lua_State* L, int table, VoxelMaterialDefinition& m, std::string& problem) {
    OptionReader r{L, table, {}}; ui::HudColor c{m.baseColor.x, m.baseColor.y, m.baseColor.z, 1.0F};
    const auto linear = [](float v) { v = std::clamp(v, 0.0F, 1.0F); return v <= 0.04045F ? v / 12.92F : std::pow((v + 0.055F) / 1.055F, 2.4F); };
    if (r.color("color", c)) m.baseColor = {linear(c.r), linear(c.g), linear(c.b), 1.0F};
    float glow = 0.0F; r.number("glow", glow); glow = std::clamp(glow, 0.0F, 100.0F); if (glow > 0.0F) { ui::HudColor g = c; (void)r.color("glow_color", g); m.emissive = {glow * linear(g.r), glow * linear(g.g), glow * linear(g.b)}; }
    r.number("roughness", m.roughness); r.number("metallic", m.metallic); r.number("specular", m.specular); r.number("clear_coat", m.clearCoat); r.number("clear_coat_roughness", m.clearCoatRoughness);
    r.number("transmission_anisotropy", m.transmissionAnisotropy);
    r.number("transmission_rotation_degrees", m.transmissionRotationDegrees);
    m.transmissionAnisotropy = std::clamp(m.transmissionAnisotropy, 0.F, 1.F);
    m.transmissionRotationDegrees = std::clamp(m.transmissionRotationDegrees, 0.F, 180.F);
    r.number("iridescence", m.iridescence); r.number("iridescence_nm", m.iridescenceThicknessNm); r.number("density", m.densityKilogramsPerCubicMeter); r.text("name", m.name);
    // Glass and gems: how much light passes, how it bends, and the colour it takes on after `depth` metres inside
    r.number("transmission", m.transmission); r.number("ior", m.indexOfRefraction); r.number("depth", m.attenuationDistanceMeters);
    ui::HudColor tint{1.0F, 1.0F, 1.0F, 1.0F}; if (r.color("tint", tint)) m.attenuationColor = {linear(tint.r), linear(tint.g), linear(tint.b)};
    m.transmission = std::clamp(m.transmission, 0.0F, 1.0F); m.indexOfRefraction = std::clamp(m.indexOfRefraction, 1.0F, 3.0F); m.attenuationDistanceMeters = std::clamp(m.attenuationDistanceMeters, 0.0F, 100.0F);
    m.roughness = std::clamp(m.roughness, 0.02F, 1.0F); m.metallic = std::clamp(m.metallic, 0.0F, 1.0F); m.specular = std::clamp(m.specular, 0.0F, 1.0F); m.clearCoat = std::clamp(m.clearCoat, 0.0F, 1.0F); m.clearCoatRoughness = std::clamp(m.clearCoatRoughness, 0.0F, 1.0F);
    m.iridescence = std::clamp(m.iridescence, 0.0F, 1.0F); m.iridescenceThicknessNm = std::clamp(m.iridescenceThicknessNm, 1.0F, 2000.0F); m.densityKilogramsPerCubicMeter = std::clamp(m.densityKilogramsPerCubicMeter, 1.0F, 30000.0F);
    problem = std::move(r.problem); return problem.empty();
}
// world.make_voxels(name, {size = {x,y,z}, voxel = metres, materials = {{...}, ...}, fill = function(x,y,z) return 0..n end})
// Pushes true, or a message and gives back false. Lua errors of `fill` are caught by lua_pcall.
DVE_APART bool make_voxels(lua_State* L) {
    auto* impl = impl_from_state(L); const std::string name = lua_tostring(L, 1); std::string problem; std::array<int, 3> size{};
    const auto fail = [&](const std::string& what) { lua_settop(L, 2); lua_pushlstring(L, what.data(), what.size()); return false; };
    OptionReader r{L, 2, {}}; auto made = std::make_shared<CookedVoxelAsset>(1U); r.number("voxel", made->voxelSizeMeters); if (!r.problem.empty()) return fail(r.problem);
    if (!(made->voxelSizeMeters >= 0.001F && made->voxelSizeMeters <= 10.0F)) return fail("voxel is a size of 0.001 to 10 metres");
    lua_getfield(L, 2, "size"); if (!lua_istable(L, -1)) return fail("size = {x, y, z} is needed");
    for (int i = 0; i < 3; ++i) { lua_rawgeti(L, -1, i + 1); size[static_cast<std::size_t>(i)] = static_cast<int>(lua_tointeger(L, -1)); lua_pop(L, 1); }
    if (size[0] < 1 || size[1] < 1 || size[2] < 1 || size[0] > 1024 || size[1] > 1024 || size[2] > 1024 || static_cast<std::int64_t>(size[0]) * size[1] * size[2] > 4'000'000) return fail("size: 1 to 1024 each way, at most 4 million together");
    lua_settop(L, 2); lua_getfield(L, 2, "materials"); if (!lua_istable(L, -1)) return fail("materials = {{color = ...}, ...} is needed");
    const int count = static_cast<int>(lua_rawlen(L, -1)); if (count < 1 || count > 254) return fail("1 to 254 materials");
    made->materials.resize(static_cast<std::size_t>(count) + 1U);
    for (int i = 1; i <= count; ++i) {
        lua_rawgeti(L, 3, i); if (!lua_istable(L, -1)) return fail("material " + std::to_string(i) + " must be a table");
        if (!read_voxel_material(L, lua_gettop(L), made->materials[static_cast<std::size_t>(i)], problem)) return fail("material " + std::to_string(i) + ": " + problem);
        lua_settop(L, 3);
    }
    lua_settop(L, 2); lua_getfield(L, 2, "fill"); if (!lua_isfunction(L, 3)) return fail("fill = function(x, y, z) is needed");
    for (int z = 0; z < size[2]; ++z) for (int y = 0; y < size[1]; ++y) for (int x = 0; x < size[0]; ++x) {
        lua_pushvalue(L, 3); lua_pushinteger(L, x); lua_pushinteger(L, y); lua_pushinteger(L, z);
        if (lua_pcall(L, 3, 1, 0) != LUA_OK) { const char* what = lua_tostring(L, -1); return fail(what != nullptr ? what : "fill failed"); }
        const auto material = lua_tointeger(L, -1); lua_settop(L, 3);
        if (material < 0 || material > count) return fail("fill gave a material that is not there");
        if (material > 0) (void)made->object.set_voxel({x, y, z}, static_cast<MaterialId>(material));
    }
    if (made->object.occupied_voxel_count() == 0U) return fail("nothing was filled in");
    impl->shapes[name] = {std::move(made), {static_cast<float>(size[0]), static_cast<float>(size[1]), static_cast<float>(size[2])}};
    lua_settop(L, 2); lua_pushboolean(L, 1); return true;
}
int l_make_voxels(lua_State* L) {
    (void)luaL_checkstring(L, 1); luaL_checktype(L, 2, LUA_TTABLE); lua_settop(L, 2);
    return make_voxels(L) ? 1 : luaL_error(L, "voxels: %s", lua_tostring(L, -1));
}
// world.spawn_voxels(name, x,y,z[, {solid=, dynamic=, structural=}]) -> id. Without `solid` nothing collides with it, it can be moved
// like a marker, and damage_sphere carves it. The place is that of the corner (0,0,0) of the shape.
int l_spawn_voxels(lua_State* L) {
    const char* name = luaL_checkstring(L, 1); const Float3 at = check_float3(L, 2); auto* impl = impl_from_state(L);
    bool solid = false, dynamic = false, structural = true;
    if (lua_istable(L, 5)) { const auto flag = [&](const char* key, bool& to) { lua_getfield(L, 5, key); if (!lua_isnil(L, -1)) to = lua_toboolean(L, -1) != 0; lua_pop(L, 1); }; flag("solid", solid); flag("dynamic", dynamic); flag("structural", structural); }
    std::string error; GameObjectId id = kInvalidGameObjectId;
    {
        const auto shape = impl->shapes.find(name);
        if (shape == impl->shapes.end()) error = std::string("there are no voxels '") + name + "'";
        else {
            const CookedVoxelAsset& from = *shape->second.asset; CookedVoxelAsset copy(1U); copy.voxelSizeMeters = from.voxelSizeMeters; copy.materials = from.materials;
            copy.object = from.object.clone();
            const RigidTransform transform = make_rigid_transform(at, {}); GameWorld& world = world_from_state(L);
            id = solid || dynamic ? world.spawn_cooked_asset(std::move(copy), name, transform, dynamic, structural, &error) : world.spawn_visual_asset(std::move(copy), name, transform, &error, from.object.revision());
        }
    }
    if (id == kInvalidGameObjectId) { lua_pushnil(L); lua_pushlstring(L, error.data(), error.size()); return 2; }
    lua_pushinteger(L, static_cast<lua_Integer>(id)); return 1;
}

// Runs another script of the content and gives back what it returns (nil: true). Each file runs once; later calls get the same value.
// Puts the loaded code, or what went wrong, on the stack. A function of its own: an error of Lua leaves by longjmp, which on Windows
// runs destructors on its way, so no string may live in the function that raises it.
DVE_APART bool load_file(lua_State* L, const char* path) {
    const ContentSource* content = impl_from_state(L)->content; ContentError problem;
    if (content == nullptr) { lua_pushliteral(L, "there is no content to read"); return false; }
    const auto code = content->read_text(path, &problem, 16ULL * 1024ULL * 1024ULL);
    if (!code) { const std::string message = "cannot read '" + std::string(path) + "': " + problem.message; lua_pushlstring(L, message.data(), message.size()); return false; }
    const std::string name = "@" + std::string(path); return luaL_loadbuffer(L, code->data(), code->size(), name.c_str()) == LUA_OK;
}
int l_run_file(lua_State* L) {
    const char* path = luaL_checkstring(L, 1); lua_settop(L, 1);
    luaL_getsubtable(L, LUA_REGISTRYINDEX, "dve.files"); lua_pushvalue(L, 1);
    if (lua_rawget(L, 2) != LUA_TNIL) return 1;
    lua_pop(L, 1);
    if (!load_file(L, path)) return luaL_error(L, "%s", lua_tostring(L, -1));
    lua_call(L, 0, 1);
    if (lua_isnil(L, -1)) { lua_pop(L, 1); lua_pushboolean(L, 1); }
    lua_pushvalue(L, 1); lua_pushvalue(L, -2); lua_rawset(L, 2);
    return 1;
}
// world.set_land("plants/meadow.veg") grows that landscape (docs/VEGETATION.md) around the scene; without a path it goes away.
int l_set_land(lua_State* L) { const char* path = luaL_optstring(L, 1, ""); if (std::strlen(path) > 1024U) return luaL_error(L, "the path is too long"); impl_from_state(L)->land = path; return 0; }
int l_take_picture(lua_State* L) { const char* name = luaL_checkstring(L, 1); auto& p = impl_from_state(L)->pictures; if (p.size() < 64U) p.emplace_back(name); return 0; }
int l_quit(lua_State* L) { impl_from_state(L)->quit = true; return 0; }

// DVE_SCRIPT_SPIKE_MS=N: an on_tick that takes longer than N ms prints where the time went.
double spike_limit_ms() {
    static const double limit = [] { const char* value = std::getenv("DVE_SCRIPT_SPIKE_MS"); return value != nullptr ? std::atof(value) : 0.0; }();
    return limit;
}
struct CallTime { const char* name; unsigned calls; double ms; };
std::vector<CallTime>& call_times() { static thread_local std::vector<CallTime> times; return times; }
int l_timed(lua_State* L) {
    const auto* entry = static_cast<const luaL_Reg*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto began = std::chrono::steady_clock::now();
    const int results = entry->func(L);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    for (CallTime& time : call_times())
        if (time.name == entry->name) { ++time.calls; time.ms += ms; return results; }
    call_times().push_back({entry->name, 1U, ms});
    return results;
}
void report_spike(lua_State* L, double total, double limit) {
    if (total < limit) return;
    auto times = call_times();
    std::sort(times.begin(), times.end(), [](const CallTime& a, const CallTime& b) { return a.ms > b.ms; });
    double inCalls = 0.0; for (const CallTime& time : times) inCalls += time.ms;
    std::printf("script_spike ms=%.1f own_lua=%.1f memory_kb=%d", total, std::max(0.0, total - inCalls), lua_gc(L, LUA_GCCOUNT, 0));
    for (std::size_t i = 0; i < times.size() && i < 6U; ++i) std::printf(" %s=%.1fms/%u", times[i].name, times[i].ms, times[i].calls);
    std::printf("\n");
}

constexpr luaL_Reg kWorldFunctions[] = {
    {"hud_caption", l_hud_caption}, {"hud_text", l_hud_text}, {"hud_bar", l_hud_bar}, {"hud_panel", l_hud_panel}, {"hud_remove", l_hud_remove}, {"hud_clear", l_hud_clear}, {"hud_font", l_hud_font},
    {"play_sound", l_play_sound}, {"play_tone", l_play_tone}, {"set_sound", l_set_sound}, {"strike_sound", l_strike_sound}, {"stop_sound", l_stop_sound}, {"stop_sounds", l_stop_sounds}, {"set_volume", l_set_volume},
    {"load_level", l_load_level}, {"level_name", l_level_name}, {"level_data", l_level_data}, {"store_data", l_store_data}, {"stored_data", l_stored_data},
    {"make_voxels", l_make_voxels}, {"spawn_voxels", l_spawn_voxels}, {"run_file", l_run_file}, {"set_land", l_set_land}, {"take_picture", l_take_picture}, {"quit", l_quit},
    {"find_by_name", l_find_by_name},
    {"find_by_tag", l_find_by_tag},
    {"find_by_group", l_find_by_group},
    {"find_by_layer", l_find_by_layer},
    {"is_enabled", l_is_enabled},
    {"set_enabled", l_set_enabled},
    {"find_by_component", l_find_by_component},
    {"get_components", l_get_components},
    {"get_component", l_get_component},
    {"add_component", l_add_component},
    {"set_component_property", l_set_component_property},
    {"remove_component", l_remove_component},
    {"set_component_enabled", l_set_component_enabled},
    {"get_position", l_get_position},
    {"set_position", l_set_position},
    {"get_rotation", l_get_rotation},
    {"set_rotation", l_set_rotation}, {"get_middle", l_get_middle}, {"set_middle", l_set_middle},
    {"get_velocity", l_get_velocity},
    {"set_velocity", l_set_velocity},
    {"apply_impulse", l_apply_impulse},
    {"apply_force", l_apply_force},
    {"damage_sphere", l_damage_sphere}, {"shatter", l_shatter}, {"set_near_fade", l_set_near_fade},
    {"raycast", l_raycast},
    {"ground_at", l_ground_at},
    {"ground_step", l_ground_step},
    {"ground_weather", l_ground_weather},
    {"ground_transition", l_ground_transition},
    {"ground_preset", l_ground_preset},
    {"ground_finish", l_ground_finish},
    {"ground_blend", l_ground_blend},
    {"ground_scatter", l_ground_scatter},
    {"ground_traffic", l_ground_traffic},
    {"ground_patch", l_ground_patch},
    {"ground_area", l_ground_area},
    {"ground_drag", l_ground_drag}, {"ground_tire", l_ground_tire},
    {"ground_instance", l_ground_instance},
    {"ground_clear", l_ground_clear},
    {"rig_info", l_rig_info},
    {"rig_turn", l_rig_turn},
    {"rig_slide", l_rig_slide},
    {"rig_scale", l_rig_scale},
    {"rig_reset", l_rig_reset},
    {"rig_bone", l_rig_bone},
    {"rig_play", l_rig_play},
    {"rig_spring", l_rig_spring},
    {"rig_stop", l_rig_stop},
    {"rig_clip", l_rig_clip},
    {"rig_clip_ground", l_rig_clip_ground},
    {"ground_init", l_ground_init},
    {"ground_stamp_foot", l_ground_stamp_foot},
    {"ground_stamp_wheel", l_ground_stamp_wheel},
    {"ground_recover", l_ground_recover},
    {"ground_query", l_ground_query},
    {"carve_init", l_carve_init},
    {"carve_segment", l_carve_segment},
    {"carve_height", l_carve_height},
    {"camera_rig_init", l_camera_rig_init},
    {"camera_rig_set_mount", l_camera_rig_set_mount},
    {"camera_rig_update", l_camera_rig_update},
    {"fireworks_launch", l_fireworks_launch},
    {"fireworks_step", l_fireworks_step},
    {"cloth_init", l_cloth_init},
    {"cloth_step", l_cloth_step},
    {"carve_volume", l_carve_volume},
    {"rig_material", l_rig_material},
    {"rig_show", l_rig_show},
    {"sphere_overlap", l_sphere_overlap},
    {"character_add", l_character_add},
    {"character_remove", l_character_remove},
    {"character_set_input", l_character_set_input},
    {"character_get", l_character_get},
    {"player_create", l_player_create},
    {"player_destroy", l_player_destroy},
    {"player_possess", l_player_possess},
    {"player_unpossess", l_player_unpossess},
    {"player_set_input", l_player_set_input},
    {"trigger_create_box", l_trigger_create_box},
    {"trigger_create_sphere", l_trigger_create_sphere},
    {"trigger_set_enabled", l_trigger_set_enabled},
    {"trigger_fired", l_trigger_fired},
    {"on_trigger", l_on_trigger},
    {"spawn_box", l_spawn_box},
    {"spawn_box3", l_spawn_box3},
    {"spawn_asset", l_spawn_asset},
    {"destroy", l_destroy},
    {"pool_create_box", l_pool_create_box},
    {"pool_acquire", l_pool_acquire},
    {"pool_release", l_pool_release},
    {"pool_available", l_pool_available},
    {"schedule_once", l_schedule_once},
    {"schedule_repeating", l_schedule_repeating},
    {"cancel_timer", l_cancel_timer},
    {"timer_handler", l_timer_handler},
    {"schedule_once_named", l_schedule_once_named},
    {"schedule_repeating_named", l_schedule_repeating_named},
    {"on_tick", l_on_tick},
    {"on_damage", l_on_damage},
    {"on_destroyed", l_on_destroyed},
    {"on_lifecycle", l_on_lifecycle},
    {"log", l_log},
    {"set_global", l_set_global},
    {"get_global", l_get_global},
    {"set_global_vector", l_set_global_vector},
    {"get_global_vector", l_get_global_vector},
    {"hud_set_interaction_prompt", l_hud_set_interaction_prompt},
    {"hud_set_tools", l_hud_set_tools},
    {"hud_select_next_tool", l_hud_select_next_tool},
    {"hud_selected_tool", l_hud_selected_tool},
    {"create_master_material", l_create_master_material},
    {"create_material_instance", l_create_material_instance},
    {"set_material_parameter", l_set_material_parameter},
    {"get_material_parameter", l_get_material_parameter},
    {"clear_material_parameters", l_clear_material_parameters},
    {"set_material_layer_weight", l_set_material_layer_weight},
    {"get_material_layer_weight", l_get_material_layer_weight},
    {"get_material", l_get_material},
    {"set_material_texturing", l_set_material_texturing},
    {"add_weathering", l_add_weathering},
    {"set_layer", l_set_layer},
    {"remove_layer", l_remove_layer},
    {"set_damage_marks", l_set_damage_marks},
    {"get_damage_marks", l_get_damage_marks},
    {"add_damage_mark", l_add_damage_mark},
    {"clear_damage_marks", l_clear_damage_marks},
    {"set_scene_light", l_set_scene_light},
    {"set_environment_scalar", l_set_environment_scalar},
    {"set_environment_vector", l_set_environment_vector},
    {"set_environment_tonemap_operator", l_set_environment_tonemap_operator},
    {"set_environment_gi_mode", l_set_environment_gi_mode},
    {"set_environment_shadow_mode", l_set_environment_shadow_mode},
    {"set_environment_sky_mode", l_set_environment_sky_mode},
    {"set_weather", l_set_weather},
    {"set_look", l_set_look},
    {"weather_at", l_weather_at},
    {"strike_lightning", l_strike_lightning},
    {"set_shadow_filter", l_set_shadow_filter},
    {"set_shadow_maps", l_set_shadow_maps},
    {"set_virtual_shadows", l_set_virtual_shadows},
    {"set_stencil_shadows", l_set_stencil_shadows},
    {"set_ray_traced_shadows", l_set_ray_traced_shadows},
    {"set_extra_lamp", l_set_extra_lamp},
    {"set_light", l_set_light},
    {"set_sight", l_set_sight},
    {"get_environment", l_get_environment},
    {"camera_force_live", l_camera_force_live},
    {"camera_clear_forced_live", l_camera_clear_forced_live},
    {"camera_set_state", l_camera_set_state},
    {"camera_start_shake", l_camera_start_shake},
    {"camera_stop_shake", l_camera_stop_shake},
    {"camera_load_sequence", l_camera_load_sequence},
    {"camera_play_sequence", l_camera_play_sequence},
    {"camera_pause_sequence", l_camera_pause_sequence},
    {"camera_stop_sequence", l_camera_stop_sequence},
    {"camera_seek_sequence", l_camera_seek_sequence},
    {"camera_set_accessibility", l_camera_set_accessibility},
    {"camera_get_accessibility", l_camera_get_accessibility},
    {"camera_get", l_camera_get},
    {"camera_save_runtime_state", l_camera_save_runtime_state},
    {"camera_load_runtime_state", l_camera_load_runtime_state},
    {"is_action_pressed", l_is_action_pressed},
    {"set_action_pressed", l_set_action_pressed},
    {"get_axis", l_get_axis},
    {"set_axis", l_set_axis},
    {"on_save", l_on_save},
    {"on_load", l_on_load},
    {"save_game", l_save_game},
    {"load_game", l_load_game},
    {"save_exists", l_save_exists},
    {nullptr, nullptr},
};

// package.searchers entry that resolves `require` through the host's ContentSource. Returns
// the loaded chunk plus its content path (Lua passes that to the chunk as the 2nd argument),
// or an explanatory string when no content file matches. The C++ work happens in a helper so
// every std::string is destroyed before luaL_error can longjmp out of the C function.
// Result: 0 = not found (message pushed), 1 = found (chunk + path pushed), -1 = load error
// (message pushed).
int search_content_module(lua_State* L, const char* name) {
    const ContentSource* content = impl_from_state(L)->content;
    if (content == nullptr) {
        lua_pushstring(L, "\n\tno game content source");
        return 0;
    }
    std::string module(name);
    std::replace(module.begin(), module.end(), '.', '/');
    const std::string candidates[] = {
        "scripts/" + module + ".lua", "scripts/" + module + "/init.lua",
        module + ".lua", module + "/init.lua"};
    std::string tried;
    for (const std::string& candidate : candidates) {
        if (!normalize_content_path(candidate) || !content->exists(candidate)) {
            tried += "\n\tno content file '" + candidate + "'";
            continue;
        }
        ContentError readError;
        const auto code = content->read_text(candidate, &readError, 16ULL * 1024ULL * 1024ULL);
        if (!code) {
            const std::string message = "error loading module '" + std::string(name) + "' from content '" +
                                        candidate + "': " + readError.message;
            lua_pushlstring(L, message.data(), message.size());
            return -1;
        }
        const std::string chunkName = "@" + candidate;
        if (luaL_loadbuffer(L, code->data(), code->size(), chunkName.c_str()) != LUA_OK) {
            const std::string message = "error loading module '" + std::string(name) + "' from content '" +
                                        candidate + "':\n\t" + (lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
            lua_pop(L, 1);
            lua_pushlstring(L, message.data(), message.size());
            return -1;
        }
        lua_pushlstring(L, candidate.data(), candidate.size());
        return 1;
    }
    lua_pushlstring(L, tried.data(), tried.size());
    return 0;
}

int l_content_searcher(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const int found = search_content_module(L, name);
    if (found < 0) return luaL_error(L, "%s", lua_tostring(L, -1));
    return found > 0 ? 2 : 1;
}

} // namespace

GameScriptHost::GameScriptHost(GameWorld& world) : impl_(std::make_unique<Impl>()) {
    impl_->world = &world;
    impl_->L = luaL_newstate();
    luaL_openlibs(impl_->L);

    lua_pushlightuserdata(impl_->L, impl_.get());
    lua_setfield(impl_->L, LUA_REGISTRYINDEX, "__dve_host_impl");

    // Insert the content searcher at package.searchers[2] (after preload, before the
    // filesystem searchers). It is inert until set_content_source() provides a source.
    if (lua_getglobal(impl_->L, "package") == LUA_TTABLE) {
        if (lua_getfield(impl_->L, -1, "searchers") == LUA_TTABLE) {
            const auto count = static_cast<lua_Integer>(lua_rawlen(impl_->L, -1));
            for (lua_Integer index = count; index >= 2; --index) {
                lua_rawgeti(impl_->L, -1, index);
                lua_rawseti(impl_->L, -2, index + 1);
            }
            lua_pushcfunction(impl_->L, l_content_searcher);
            lua_rawseti(impl_->L, -2, count >= 1 ? 2 : 1);
        }
        lua_pop(impl_->L, 1);
    }
    lua_pop(impl_->L, 1);

    lua_newtable(impl_->L);
    luaL_setfuncs(impl_->L, kWorldFunctions, 0);
    if (spike_limit_ms() > 0.0) { // time every world call, to say what a slow frame did
        for (const luaL_Reg& entry : kWorldFunctions) {
            if (entry.name == nullptr) break;
            lua_pushlightuserdata(impl_->L, const_cast<luaL_Reg*>(&entry));
            lua_pushcclosure(impl_->L, l_timed, 1);
            lua_setfield(impl_->L, -2, entry.name);
        }
    }
    lua_setglobal(impl_->L, "world");

    Impl* impl = impl_.get();
    world.on_tick([impl](float dt) {
        const double limit = spike_limit_ms();
        if (limit > 0.0) call_times().clear();
        const auto began = std::chrono::steady_clock::now();
        for (int ref : impl->tickRefs) {
            lua_rawgeti(impl->L, LUA_REGISTRYINDEX, ref);
            lua_pushnumber(impl->L, dt);
            if (lua_pcall(impl->L, 1, 0, 0) != LUA_OK) report_callback_error(impl->L, "on_tick");
        }
        if (limit > 0.0) report_spike(impl->L, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count(), limit);
    });
    world.on_damage([impl](const GameDamageEvent& event) {
        for (int ref : impl->damageRefs) {
            lua_rawgeti(impl->L, LUA_REGISTRYINDEX, ref);
            lua_pushinteger(impl->L, static_cast<lua_Integer>(event.objectId));
            push_float3_table(impl->L, event.worldCenter);
            lua_pushnumber(impl->L, event.radius);
            lua_pushinteger(impl->L, static_cast<lua_Integer>(event.removedVoxelCount));
            lua_pushboolean(impl->L, event.destroyed);
            lua_newtable(impl->L);
            for (std::size_t i = 0; i < event.newFragmentIds.size(); ++i) {
                lua_pushinteger(impl->L, static_cast<lua_Integer>(event.newFragmentIds[i]));
                lua_rawseti(impl->L, -2, static_cast<int>(i + 1));
            }
            if (lua_pcall(impl->L, 6, 0, 0) != LUA_OK) report_callback_error(impl->L, "on_damage");
        }
    });
    world.on_destroyed([impl](GameObjectId id) {
        for (int ref : impl->destroyRefs) {
            lua_rawgeti(impl->L, LUA_REGISTRYINDEX, ref);
            lua_pushinteger(impl->L, static_cast<lua_Integer>(id));
            if (lua_pcall(impl->L, 1, 0, 0) != LUA_OK) report_callback_error(impl->L, "on_destroyed");
        }
    });
    world.on_lifecycle([impl](const GameLifecycleEvent& event) {
        for (int ref : impl->lifecycleRefs) {
            lua_rawgeti(impl->L, LUA_REGISTRYINDEX, ref);
            lua_pushstring(impl->L, lifecycle_kind_name(event.kind));
            lua_pushinteger(impl->L, static_cast<lua_Integer>(event.objectId));
            lua_pushinteger(impl->L, static_cast<lua_Integer>(event.otherObjectId));
            lua_pushinteger(impl->L, static_cast<lua_Integer>(event.componentId));
            lua_pushlstring(impl->L, event.componentType.data(), event.componentType.size());
            lua_pushlstring(impl->L, event.poolName.data(), event.poolName.size());
            if (lua_pcall(impl->L, 6, 0, 0) != LUA_OK) report_callback_error(impl->L, "on_lifecycle");
        }
    });
    world.gameplay().on_trigger([impl](const TriggerEvent& event) {
        const char* kind = event.kind == TriggerEventKind::Enter ? "enter"
            : event.kind == TriggerEventKind::Stay ? "stay" : "exit";
        for (int ref : impl->triggerRefs) {
            lua_rawgeti(impl->L, LUA_REGISTRYINDEX, ref);
            lua_pushinteger(impl->L, static_cast<lua_Integer>(event.trigger));
            lua_pushstring(impl->L, kind);
            lua_pushinteger(impl->L, static_cast<lua_Integer>(event.object));
            lua_pushinteger(impl->L, static_cast<lua_Integer>(event.fixedTick));
            if (lua_pcall(impl->L, 4, 0, 0) != LUA_OK) report_callback_error(impl->L, "on_trigger");
        }
    });
}

GameScriptHost::~GameScriptHost() {
    if (impl_ && impl_->L) lua_close(impl_->L);
}

bool GameScriptHost::run_string(const std::string& code, const std::string& chunkName, std::string* error) {
    lua_State* L = impl_->L;
    if (luaL_loadbuffer(L, code.data(), code.size(), chunkName.c_str()) != LUA_OK ||
        lua_pcall(L, 0, 0, 0) != LUA_OK) {
        if (error) *error = lua_tostring(L, -1);
        lua_pop(L, 1);
        return false;
    }
    return true;
}

bool check_lua_syntax(std::string_view code, std::string* error) {
    lua_State* state = luaL_newstate();
    if (state == nullptr) {
        if (error) *error = "could not create a Lua state for syntax checking";
        return false;
    }
    const bool ok = luaL_loadbuffer(state, code.data(), code.size(), "syntax-check") == LUA_OK;
    if (!ok && error) *error = lua_tostring(state, -1);
    lua_close(state);
    return ok;
}

void GameScriptHost::set_log_sink(LogSink sink) { impl_->logSink = std::move(sink); }

void GameScriptHost::set_content_source(const ContentSource* content) { impl_->content = content; }

const ContentSource* GameScriptHost::content_source() const noexcept { return impl_->content; }

bool GameScriptHost::run_content_file(std::string_view contentPath, std::string* error) {
    if (impl_->content == nullptr) {
        if (error) *error = "no content source set";
        return false;
    }
    ContentError readError;
    const auto code = impl_->content->read_text(contentPath, &readError, 16ULL * 1024ULL * 1024ULL);
    if (!code) {
        if (error) *error = "could not read script '" + std::string(contentPath) + "': " +
                            (readError.message.empty() ? to_string(readError.code) : readError.message);
        return false;
    }
    return run_string(*code, "@" + std::string(contentPath), error);
}

bool GameScriptHost::run_file(const std::filesystem::path& path, std::string* error) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        if (error) *error = "could not open " + path.string();
        return false;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return run_string(buffer.str(), path.string(), error);
}

std::size_t GameScriptHost::tick_listener_count() const noexcept { return impl_->tickRefs.size(); }
std::size_t GameScriptHost::damage_listener_count() const noexcept { return impl_->damageRefs.size(); }
std::size_t GameScriptHost::destroyed_listener_count() const noexcept { return impl_->destroyRefs.size(); }

void GameScriptHost::set_global_number(const std::string& key, double value) { restore_script_global(impl_.get(), key, value); }
std::optional<double> GameScriptHost::global_number(const std::string& key) const {
    const auto it = impl_->globals.find(key);
    if (it == impl_->globals.end()) return std::nullopt;
    return it->second;
}

std::optional<Float4> GameScriptHost::global_vector(const std::string& key) const {
    const auto it = impl_->globalVectors.find(key);
    if (it == impl_->globalVectors.end()) return std::nullopt;
    return it->second;
}


std::optional<std::vector<std::byte>> GameScriptHost::save_state(std::string* error) const {
    lua_State* L = impl_->L;
    const int top = lua_gettop(L);
    ScriptStateWriter w;
    w.u32(kScriptStateMagic);
    const SavedLights lights = lights_of(impl_->environment); const bool ownLights = lights != lights_of(RenderEnvironment{});
    w.u32(ownLights ? kScriptStateVersion : 7U); // without lights of its own, builds from before them can open it
    std::vector<std::pair<std::string, double>> globals(impl_->globals.begin(), impl_->globals.end());
    std::sort(globals.begin(), globals.end());
    w.u32(static_cast<std::uint32_t>(globals.size()));
    for (const auto& [key, value] : globals) {
        w.bytes(key.data(), key.size());
        w.u64(std::bit_cast<std::uint64_t>(value));
    }
    std::vector<std::pair<std::string, Float4>> vectors(impl_->globalVectors.begin(), impl_->globalVectors.end());
    std::sort(vectors.begin(), vectors.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    w.u32(static_cast<std::uint32_t>(vectors.size()));
    for (const auto& [key, value] : vectors) {
        w.bytes(key.data(), key.size());
        w.u32(std::bit_cast<std::uint32_t>(value.x)); w.u32(std::bit_cast<std::uint32_t>(value.y));
        w.u32(std::bit_cast<std::uint32_t>(value.z)); w.u32(std::bit_cast<std::uint32_t>(value.w));
    }
    w.u32(static_cast<std::uint32_t>(impl_->saveRefs.size()));
    for (const auto& [key, ref] : impl_->saveRefs) {
        lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
        if (lua_pcall(L, 0, 1, 0) != LUA_OK) {
            const char* message = lua_tostring(L, -1);
            if (error) *error = "on_save('" + key + "') raised: " + (message ? message : "unknown Lua error");
            lua_settop(L, top);
            return std::nullopt;
        }
        w.bytes(key.data(), key.size());
        std::vector<const void*> active;
        const bool ok = write_script_value(L, lua_gettop(L), w, 0, active, "on_save('" + key + "') result");
        lua_settop(L, top);
        if (!ok) {
            if (error) *error = w.error;
            return std::nullopt;
        }
    }
    write_environment(w, impl_->environment);
    write_environment_fog(w, impl_->environment);
    write_environment_fog_height(w, impl_->environment);
    const auto lighting = encode_scene_lighting(impl_->environment);
    w.bytes(lighting.data(), lighting.size());
    write_environment_sky(w, impl_->environment);
    write_environment_volumetric_fog(w, impl_->environment);
    if (ownLights) write_environment_lights(w, lights);
    w.bytes(impl_->hud.interaction_prompt().data(), impl_->hud.interaction_prompt().size());
    w.u32(static_cast<std::uint32_t>(impl_->hud.tools().size()));
    for (const ui::ToolWheelEntry& tool : impl_->hud.tools()) {
        w.bytes(tool.id.data(), tool.id.size());
        w.bytes(tool.label.data(), tool.label.size());
        w.u8(tool.enabled ? 1U : 0U);
    }
    w.u64(static_cast<std::uint64_t>(impl_->hud.selected_index()));
    const auto materials = impl_->materials.capture_runtime_overrides();
    w.u32(static_cast<std::uint32_t>(materials.size()));
    for (const MaterialRuntimeOverrideState& material : materials) {
        w.u32(material.materialId);
        w.u32(static_cast<std::uint32_t>(material.scalars.size()));
        for (const auto& [name, value] : material.scalars) { w.bytes(name.data(), name.size()); w.u32(std::bit_cast<std::uint32_t>(value)); }
        w.u32(static_cast<std::uint32_t>(material.vectors.size()));
        for (const auto& [name, value] : material.vectors) {
            w.bytes(name.data(), name.size());
            w.u32(std::bit_cast<std::uint32_t>(value.x)); w.u32(std::bit_cast<std::uint32_t>(value.y));
            w.u32(std::bit_cast<std::uint32_t>(value.z)); w.u32(std::bit_cast<std::uint32_t>(value.w));
        }
        w.u32(static_cast<std::uint32_t>(material.layerWeights.size()));
        for (const auto& [layer, value] : material.layerWeights) { w.u32(layer); w.u32(std::bit_cast<std::uint32_t>(value)); }
    }
    // Named timers still scheduled in the world (a fired one-shot has already been released).
    std::vector<std::pair<std::uint64_t, const Impl::NamedTimer*>> named;
    for (const auto& [id, timer] : impl_->namedTimers)
        if (impl_->world->has_timer(id)) named.emplace_back(id, &timer);
    w.u32(static_cast<std::uint32_t>(named.size()));
    for (const auto& [id, timer] : named) {
        w.u64(id);
        w.bytes(timer->handler.data(), timer->handler.size());
        w.u8(timer->repeating ? 1U : 0U);
        if (timer->dataRef != LUA_NOREF) lua_rawgeti(L, LUA_REGISTRYINDEX, timer->dataRef);
        else lua_pushnil(L);
        std::vector<const void*> active;
        const bool ok = write_script_value(L, lua_gettop(L), w, 0, active,
                                           "data of named timer '" + timer->handler + "'");
        lua_settop(L, top);
        if (!ok) {
            if (error) *error = w.error;
            return std::nullopt;
        }
    }
    if (w.over_limit()) {
        if (error) *error = w.error;
        return std::nullopt;
    }
    return std::move(w.out);
}

bool GameScriptHost::load_state(std::span<const std::byte> bytes, std::string* error) {
    ScriptStateContents contents;
    if (!parse_script_state(bytes, contents, error)) return false;
    Impl* impl = impl_.get();
    for (const auto& [key, value] : contents.globals) restore_script_global(impl, key, value);
    for (const auto& [key, value] : contents.vectors) restore_script_vector(impl, key, value);
    lua_State* L = impl->L;
    const int top = lua_gettop(L);
    if (contents.version >= 2U) {
        const auto warn = [&](const std::string& message) { if (impl->logSink) impl->logSink(true, message); };
        if (contents.environment) {
            std::string environmentError;
            if (contents.environment->validate(&environmentError)) impl->environment = *contents.environment;
            else warn("saved render environment is invalid, keeping the boot environment: " + environmentError);
        }
        impl->hud.restore(contents.hudPrompt, contents.hudTools, static_cast<std::size_t>(contents.hudSelected));
        std::vector<std::string> materialWarnings;
        (void)impl->materials.restore_runtime_overrides(contents.materials, &materialWarnings);
        for (const std::string& message : materialWarnings) warn("saved " + message);
        // Named timers: replace the boot's bookkeeping with the saved one, then re-attach the
        // timers GameWorld kept unbound (a boot-scheduled timer with the same id is already
        // bound to the same id-based callback).
        for (auto& [id, timer] : impl->namedTimers)
            if (timer.dataRef != LUA_NOREF) luaL_unref(L, LUA_REGISTRYINDEX, timer.dataRef);
        impl->namedTimers.clear();
        const std::vector<GameWorld::TimerId> unbound = impl->world->unbound_timer_ids();
        const std::set<GameWorld::TimerId> unboundSet(unbound.begin(), unbound.end());
        for (const ScriptStateNamedTimer& saved : contents.namedTimers) {
            if (!impl->timerHandlers.contains(saved.handler)) {
                warn("save has a named timer for '" + saved.handler + "' but no world.timer_handler('" + saved.handler + "') is registered");
                continue;
            }
            ScriptStateReader reader{bytes, saved.dataOffset, {}};
            if (!read_script_value(L, reader, 0, false)) {   // validated above; defensive
                lua_settop(L, top);
                if (error) *error = reader.error;
                return false;
            }
            int dataRef = LUA_NOREF;
            if (lua_isnil(L, -1)) lua_pop(L, 1);
            else dataRef = luaL_ref(L, LUA_REGISTRYINDEX);
            impl->namedTimers[saved.id] = {saved.handler, dataRef, saved.repeating};
            if (unboundSet.contains(saved.id)) (void)impl->world->bind_restored_timer(saved.id, named_timer_callback(L, impl, saved.id));
        }
    }
    for (const auto& [key, offset] : contents.tables) {
        const auto handler = impl->loadRefs.find(key);
        if (handler == impl->loadRefs.end()) {
            if (impl->logSink) impl->logSink(true, "save has state for '" + key + "' but no world.on_load('" + key + "') handler");
            continue;
        }
        lua_rawgeti(L, LUA_REGISTRYINDEX, handler->second);
        ScriptStateReader reader{bytes, offset, {}};
        if (!read_script_value(L, reader, 0, false)) {   // validated above; defensive
            lua_settop(L, top);
            if (error) *error = reader.error;
            return false;
        }
        if (lua_pcall(L, 1, 0, 0) != LUA_OK) report_callback_error(L, "on_load");
        lua_settop(L, top);
    }
    return true;
}

std::size_t GameScriptHost::save_handler_count() const noexcept { return impl_->saveRefs.size(); }
std::size_t GameScriptHost::load_handler_count() const noexcept { return impl_->loadRefs.size(); }
void GameScriptHost::set_save_request_handler(SaveRequestHandler handler) { impl_->saveRequests = std::move(handler); }

std::uint64_t GameScriptHost::ground_revision() const { return impl_->scatterRevision; }

const std::vector<player::StreamPlacement>& GameScriptHost::ground_instances() const {
    return impl_->scatter.instances;
}
void GameScriptHost::set_level_request_handler(LevelRequestHandler handler) { impl_->levelRequests = std::move(handler); }
void GameScriptHost::set_data_store(DataStore store) { impl_->dataStore = std::move(store); }
bool GameScriptHost::set_level(std::string name, std::vector<std::byte> data, std::string* error) {
    if (!data.empty()) {
        ScriptStateReader r{data, 0U, {}};
        if (!read_script_value(nullptr, r, 0, false)) { if (error) *error = "level data: " + r.error; return false; }
    }
    impl_->level = std::move(name); impl_->levelData = std::move(data);
    return true;
}
void GameScriptHost::set_subtitles_enabled(bool enabled) noexcept { impl_->subtitlesEnabled=enabled; }
const ui::HudCanvas& GameScriptHost::hud_canvas() const noexcept { return impl_->canvas; }
const std::vector<std::pair<std::string, std::string>>& GameScriptHost::hud_fonts() const noexcept { return impl_->fonts; }
std::vector<ScriptSoundCommand> GameScriptHost::take_sounds() { return std::exchange(impl_->sounds, {}); }
const std::string& GameScriptHost::land() const noexcept { return impl_->land; }
std::vector<std::string> GameScriptHost::take_pictures() { return std::exchange(impl_->pictures, {}); }
bool GameScriptHost::take_quit() noexcept { return std::exchange(impl_->quit, false); }

const ui::GameHudModel& GameScriptHost::hud_model() const { return impl_->hud; }
const MaterialLibrary& GameScriptHost::material_library() const { return impl_->materials; }
const MaterialParameterCollection& GameScriptHost::material_parameter_collection() const {
    return impl_->materials.parameter_collection();
}
const RenderEnvironment& GameScriptHost::environment() const { return impl_->environment; }

bool GameScriptHost::set_environment(const RenderEnvironment& environment, std::string* error) {
    if (!environment.validate(error)) return false;
    impl_->environment = environment;
    return true;
}

} // namespace dve
