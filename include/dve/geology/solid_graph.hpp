#pragma once
// ============================================================================
// DVE-ProceduralGeology — Node graphs that make solid things, not just surfaces (MIT)
//
// Like a texture graph, but each wire carries a whole solid: its shape and the rock at every point
// inside it. One graph therefore gives voxels, polygons and flat pictures that always agree, and a cut
// or a blast crater shows the right rock inside.
//
//   SolidGraph g = SolidGraph::parse(text);            // or build it with add() and set()
//   SolidEvaluator run;
//   SolidPtr s = run.solid(g, "section");
//   ProceduralShape shape = solid_shape(*s, 0.2f);     // for build_voxels() and build_polygons()
//
// A graph is plain text, one node per line:
//   lime  = Rock kind=limestone hardness=3
//   beds  = Beds rocks=@lime,@shale thickness=4,2
//   bent  = Fold in=@beds height=6 wavelength=50        # @name is a wire
// Results are cached by content, so changing one setting only redoes the nodes after it.
//
// A number may be a formula, and a Dial is a number that many nodes share:
//   scale = Dial value=2 low=1 high=5
//   beds  = Beds rocks=@lime,@shale thickness=$scale*2,$scale
// A group is a node made of other nodes. Its Input and Dial nodes become the settings of the new node:
//   group Cracked
//   stone = Input kind=solid
//   size  = Dial value=0.3
//   parts = Break in=@stone size=$size
//   out   = Output in=@parts
//   end
//   ruin  = Cracked stone=@block size=0.2
// ============================================================================

#include <cmath>

#include "dve/cryo/snowflake_grow.hpp"
#include "graph_formula.hpp"
#include "mineral_controls.hpp"
#include "rock_types.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <variant>

namespace dve::geo {

using RockPtr = std::shared_ptr<const RockStyle>;
using LookFn = std::function<SurfaceLook(Vec3, Vec3)>;

struct Matter {
    float distance{1.0e6f};          // < 0 inside
    const RockStyle* rock{nullptr};
    const LookFn* look{nullptr};     // set for things with colours of their own, such as crystals
    Vec3  local{};                   // place in the rock's own frame: layers stay layers after folding
    float heat{0.0f}, grade{0.0f}, strain{0.0f}, chill{0.0f};
    float light{1.0f}, rough{0.0f};  // colour multiplier and extra roughness from formulas
    const SpecimenScene* specimen{nullptr}; // with `look`: the mineral specimen it belongs to; the look's tag is its material + 1
};

// A mineral specimen inside a solid: point p of the specimen lies at x * p.x + y * p.y + z * p.z + at
struct CrystalPlace {
    std::shared_ptr<const SpecimenScene> scene{};
    Vec3 x{1.0f, 0.0f, 0.0f}, y{0.0f, 1.0f, 0.0f}, z{0.0f, 0.0f, 1.0f}, at{};
};

struct Solid;
using SolidPtr = std::shared_ptr<const Solid>;
struct Solid {
    std::function<Matter(Vec3)> at{};
    std::function<float(Vec3)> quick{}; // optional: the distance alone, when that is much faster
    [[nodiscard]] float distance(Vec3 p) const { return quick ? quick(p) : at(p).distance; }
    Vec3  min{-60.0f, -40.0f, -20.0f}, max{60.0f, 40.0f, 20.0f};
    bool  steady{true};              // false: `distance` may overshoot (custom formulas), so nothing may be skipped
    bool  bounded{false};            // false: ground without an end; cut it with a Section first
    float detail{0.2f};              // sensible cell size, metres
    std::vector<RockPtr> rocks{};    // everything it may contain, for legends
    std::shared_ptr<const SpecimenScene> scene{}; // a mineral specimen with its full optical materials
    // The specimens it was put together from, so a renderer can look into clear crystals. Empty once space was bent.
    std::vector<CrystalPlace> crystals{};
    // A grown snow crystal, for a picture maker that can see into ice. `ice_unit`: metres for one unit of its grid.
    std::shared_ptr<const dve::cryo::SnowflakeField> ice{};
    float ice_unit{1.0f};
    bool  ice_upright{false};        // its c axis points up, not at the viewer
    Vec3  ice_backdrop{0.16f, 0.30f, 0.62f};
    bool  ice_gem{false};
    float ice_fire{0.5f};
    bool  whole{true};               // the crystals are complete: nothing was cut from them or added to them
    SolidPtr rest{};                 // with whole crystals: everything else, or null when there is nothing else
};

[[nodiscard]] inline SurfaceLook matter_look(const Matter& m, Vec3 p, Vec3 n, float footprint) {
    SurfaceLook l{};
    if (m.look != nullptr) l = (*m.look)(p, n);
    else if (m.rock != nullptr) l = rock_look(*m.rock, {m.local, footprint, m.heat, m.grade, m.strain, m.chill});
    if (m.light != 1.0f) l.color = {clamp01(l.color.x * m.light), clamp01(l.color.y * m.light), clamp01(l.color.z * m.light)};
    if (m.rough != 0.0f) l.roughness = std::clamp(l.roughness + m.rough, 0.03f, 1.0f);
    return l;
}

// Shape and colours at a chosen cell size
[[nodiscard]] inline ProceduralShape solid_shape(SolidPtr s, float cell, std::string name = "graph") {
    ProceduralShape out{};
    out.name = std::move(name);
    out.min = s->min;
    out.max = s->max;
    out.detail_m = cell;
    out.steady = s->steady;
    out.distance = [s](Vec3 p) { return s->distance(p); };
    out.look = [s, cell](Vec3 p, Vec3 n) {
        return matter_look(s->at(p - n * (0.35f * cell)), p, n, 0.5f * cell);
    };
    return out;
}

// A grown snow crystal as a solid, `size` metres across. A plate faces the viewer; a column stands upright.
[[nodiscard]] inline std::shared_ptr<Solid> snowflake_solid(std::shared_ptr<const dve::cryo::SnowflakeField> f, float size, Vec3 tint) {
    const float half_w = std::max({f->radius, f->half_height, f->dx});
    const float k = size / (2.0f * half_w); // metres for one unit of the grid
    const bool column = f->half_height > f->radius;
    // how thick the ice is above each cell: thick ridges show white, thin ice deeper and bluer
    auto thick = std::make_shared<std::vector<float>>(static_cast<std::size_t>(f->nx) * f->ny, 0.0f);
    float most = 1.0f;
    for (int z = 0; z < f->nz; ++z)
        for (int y = 0; y < f->ny; ++y)
            for (int x = 0; x < f->nx; ++x)
                if (f->at(x, y, z) > 0.0f) most = std::max((*thick)[static_cast<std::size_t>(y) * f->nx + x] += 1.0f, most);
    const auto look = std::make_shared<const LookFn>([f, thick, most, k, column, tint](Vec3 p, Vec3) {
        const float a = p.x / k, b = (column ? p.z : p.y) / k;
        const int x = std::clamp(static_cast<int>(a / f->dx + 0.5f * static_cast<float>(f->nx)), 0, f->nx - 1);
        const int y = std::clamp(static_cast<int>(b / f->dx + 0.5f * static_cast<float>(f->ny)), 0, f->ny - 1);
        const float t = std::sqrt(clamp01((*thick)[static_cast<std::size_t>(y) * f->nx + x] / most));
        SurfaceLook l{};
        l.color = {clamp01((0.30f + 0.60f * t) * tint.x), clamp01((0.45f + 0.49f * t) * tint.y), clamp01((0.66f + 0.32f * t) * tint.z)};
        l.roughness = 0.10f + 0.12f * t;
        return l;
    });
    auto s = std::make_shared<Solid>();
    const float r = f->radius * k + 2.0f * f->dx * k, h = f->half_height * k + 2.0f * f->dx * k;
    s->min = column ? Vec3{-r, -h, -r} : Vec3{-r, -r, -h};
    s->max = s->min * -1.0f;
    s->bounded = true;
    s->detail = std::max(f->dx * k, size / 260.0f);
    s->ice = f; s->ice_unit = k; s->ice_upright = column;
    const auto distance = [f, k, column, hi = s->max](Vec3 p) {
        const float out = std::max({std::fabs(p.x) - hi.x, std::fabs(p.y) - hi.y, std::fabs(p.z) - hi.z});
        const float phi = std::clamp(column ? f->sample(p.x / k, p.z / k, p.y / k) : f->sample(p.x / k, p.y / k, p.z / k), -0.995f, 0.995f);
        // phi is tanh across the surface; 0.6 keeps the distance from overshooting where the c axis is squeezed
        const float d = -0.6f * 1.4142135f * std::atanh(phi) * k;
        return std::max(d, out);
    };
    s->quick = distance;
    s->at = [distance, look](Vec3 p) { Matter m{}; m.distance = distance(p); m.look = look.get(); m.local = p; return m; };
    return s;
}

class GraphError : public std::runtime_error {
public:
    GraphError(std::string where, const std::string& what) : std::runtime_error(where.empty() ? what : where + ": " + what), node(std::move(where)) {}
    std::string node;
};

// ---- node descriptions ----------------------------------------------------------
enum class SettingKind : std::uint8_t { Number, Numbers, Choice, Color, RockWire, SolidWire, RockWires, SolidWires, Formula };
struct SettingInfo {
    std::string name{};
    SettingKind kind{SettingKind::Number};
    std::string preset{};                  // default; empty wires are errors unless `optional`
    float low{0.0f}, high{1.0f};
    std::vector<std::string> choices{};
    std::string help{};
    bool optional{false};
};

using GraphValue = std::variant<std::monostate, RockPtr, SolidPtr>;

class NodeInputs { // settings of one node, checked and turned into values
public:
    std::map<std::string, std::vector<float>, std::less<>> numbers{};
    std::map<std::string, std::string, std::less<>> texts{};
    std::map<std::string, std::vector<GraphValue>, std::less<>> wires{};
    std::map<std::string, std::shared_ptr<const Formula>, std::less<>> formulas{};
    [[nodiscard]] float num(std::string_view n) const { return numbers.find(n)->second.at(0); }
    [[nodiscard]] Vec3 color(std::string_view n) const { const auto& v = numbers.find(n)->second; return {v.at(0), v.at(1), v.at(2)}; }
    [[nodiscard]] std::uint32_t seed() const { return static_cast<std::uint32_t>(num("seed")); }
    [[nodiscard]] SolidPtr solid(std::string_view n) const { const auto it = wires.find(n); return it == wires.end() || it->second.empty() ? nullptr : std::get<SolidPtr>(it->second[0]); }
    [[nodiscard]] RockPtr rock(std::string_view n) const { const auto it = wires.find(n); return it == wires.end() || it->second.empty() ? nullptr : std::get<RockPtr>(it->second[0]); }
};

struct NodeType {
    std::string name{}, group{}, help{};
    bool makes_rock{false}; // otherwise a solid
    std::vector<SettingInfo> settings{};
    std::function<GraphValue(const NodeInputs&)> make{};
};
[[nodiscard]] inline const std::vector<NodeType>& node_types();
[[nodiscard]] inline const NodeType* find_node_type(std::string_view name) {
    for (const auto& t : node_types()) if (t.name == name) return &t;
    return nullptr;
}

// ---- the graph ---------------------------------------------------------------------
struct GraphNode {
    std::string name{}, type{};
    std::vector<std::pair<std::string, std::string>> settings{}; // as written; wires start with @
    int line{0};
    std::string missing{}; // flat graphs only: the group node whose input was left empty
    [[nodiscard]] const std::string* find(std::string_view key) const noexcept {
        for (const auto& [k, v] : settings) if (k == key) return &v;
        return nullptr;
    }
};
struct GraphGroup { // a node type made of other nodes
    std::string name{};
    std::vector<GraphNode> nodes{};
};

class SolidGraph {
public:
    std::vector<GraphNode> nodes{};
    std::vector<GraphGroup> groups{};

    [[nodiscard]] const GraphNode* find(std::string_view name) const noexcept {
        for (const auto& n : nodes) if (n.name == name) return &n;
        return nullptr;
    }
    [[nodiscard]] const GraphGroup* find_group(std::string_view name) const noexcept {
        for (const auto& g : groups) if (g.name == name) return &g;
        return nullptr;
    }
    GraphNode& add(std::string name, std::string type) { return add_to(nodes, std::move(name), std::move(type)); }
    void set(std::string_view node, const std::string& key, std::string value) {
        for (auto& n : nodes) {
            if (n.name != node) continue;
            for (auto& [k, v] : n.settings) if (k == key) { v = std::move(value); return; }
            n.settings.emplace_back(key, std::move(value));
            return;
        }
        throw GraphError(std::string(node), "no node has this name");
    }
    [[nodiscard]] std::string text() const {
        std::string out;
        const auto rows = [&](const std::vector<GraphNode>& list) {
            for (const auto& n : list) {
                out += n.name + " = " + n.type;
                for (const auto& [k, v] : n.settings) out += " " + k + "=" + v;
                out += "\n";
            }
        };
        for (const auto& g : groups) { out += "group " + g.name + "\n"; rows(g.nodes); out += "end\n"; }
        rows(nodes);
        return out;
    }
    [[nodiscard]] static SolidGraph parse(const std::string& text) {
        SolidGraph g{};
        std::istringstream in(text);
        std::string row;
        bool inside = false; // of a group
        for (int line = 1; std::getline(in, row); ++line) {
            if (const auto c = row.find('#'); c != std::string::npos) row.resize(c);
            for (char& c : row) if (c == '\r' || c == '\t') c = ' ';
            std::istringstream words(row);
            std::string name, equals, type, word;
            if (!(words >> name)) continue;
            const std::string where = "line " + std::to_string(line);
            const bool more = static_cast<bool>(words >> equals);
            if (name == "end" && !more) {
                if (!inside) throw GraphError(where, "'end' without a group");
                inside = false;
                continue;
            }
            if (name == "group" && more && equals != "=") {
                if (inside) throw GraphError(where, "a group cannot be written inside another; use it as a node instead");
                if (words >> word) throw GraphError(where, "write: group Name");
                if (!good_name(equals)) throw GraphError(where, "a group name is made of letters, digits and _");
                if (find_node_type(equals) != nullptr || g.find_group(equals) != nullptr) throw GraphError(where, "there already is a node type called " + equals);
                g.groups.push_back({equals, {}});
                inside = true;
                continue;
            }
            if (!more || !(words >> type) || equals != "=") throw GraphError(where, "write: name = Type setting=value ...");
            GraphNode& n = add_to(inside ? g.groups.back().nodes : g.nodes, name, type);
            n.line = line;
            while (words >> word) {
                const auto e = word.find('=');
                if (e == std::string::npos || e == 0 || e + 1 == word.size()) throw GraphError(where, "'" + word + "' is not setting=value");
                if (n.find(word.substr(0, e)) != nullptr) throw GraphError(where, "'" + word.substr(0, e) + "' is set twice");
                n.settings.emplace_back(word.substr(0, e), word.substr(e + 1));
            }
        }
        if (inside) throw GraphError(g.groups.back().name, "this group has no 'end'");
        return g;
    }
    [[nodiscard]] static bool good_name(std::string_view s) noexcept {
        return !s.empty() && s.size() <= 64U && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isalnum(c) != 0 || c == '_'; });
    }

private:
    static GraphNode& add_to(std::vector<GraphNode>& list, std::string name, std::string type) {
        if (!good_name(name)) throw GraphError(name, "a node name is made of letters, digits and _");
        for (const auto& n : list) if (n.name == name) throw GraphError(name, "two nodes have this name");
        list.push_back({std::move(name), std::move(type), {}, 0, {}});
        return list.back();
    }
};

// The same graph with every group node replaced by its contents. Node `a` inside group node `w` is called `w.a`.
class FlatGraph {
public:
    // `inside`: work on the contents of this group itself instead of the whole graph
    explicit FlatGraph(const SolidGraph& g, const std::string& inside = "") : graph_(g) {
        if (inside.empty()) { spread(g.nodes, ""); return; }
        const GraphGroup* group = g.find_group(inside);
        if (group == nullptr) throw GraphError("", "there is no group called '" + inside + "'");
        open_.push_back(inside);
        spread(group->nodes, "");
    }
    [[nodiscard]] const GraphNode* find(const std::string& name) const {
        const auto it = nodes_.find(name);
        return it == nodes_.end() ? nullptr : &it->second;
    }

private:
    const SolidGraph& graph_;
    std::unordered_map<std::string, GraphNode> nodes_{};
    std::vector<std::string> open_{};

    void put(GraphNode n) {
        if (nodes_.size() >= 20000U) throw GraphError("", "the groups make more than 20000 nodes");
        std::string name = n.name;
        nodes_.insert_or_assign(std::move(name), std::move(n));
    }
    // @a and $a mean the neighbours of the node they are written in
    [[nodiscard]] static std::string full(const std::string& text, const std::string& prefix) {
        if (prefix.empty()) return text;
        std::string out;
        for (const char c : text) { out += c; if (c == '@' || c == '$') out += prefix; }
        return out;
    }
    void spread(const std::vector<GraphNode>& list, const std::string& prefix) {
        for (const GraphNode& n : list) {
            GraphNode q = n;
            q.name = prefix + n.name;
            for (auto& [k, v] : q.settings) v = full(v, prefix);
            const GraphGroup* group = graph_.find_group(n.type);
            if (group == nullptr) { if (!nodes_.contains(q.name)) put(std::move(q)); continue; }
            if (std::find(open_.begin(), open_.end(), group->name) != open_.end()) throw GraphError(q.name, "the group " + group->name + " contains itself");
            open_.push_back(group->name);
            const std::string own = q.name + ".";
            for (const auto& [k, v] : q.settings) {
                const auto it = std::find_if(group->nodes.begin(), group->nodes.end(), [&key = k](const GraphNode& m) { return m.name == key; });
                if (k != "ui" && (it == group->nodes.end() || (it->type != "Input" && it->type != "Dial"))) throw GraphError(q.name, group->name + " has no setting '" + k + "'");
            }
            const GraphNode* result = nullptr;
            for (const GraphNode& m : group->nodes) {
                if (m.type == "Output") {
                    if (result != nullptr) throw GraphError(group->name, "a group has one Output");
                    result = &m;
                }
                const std::string* given = q.find(m.name);
                if (m.type == "Input") {
                    GraphNode w{own + m.name, given != nullptr ? "Output" : "Input", {}, m.line, q.name};
                    if (given != nullptr) w.settings.emplace_back("in", *given);
                    if (const std::string* kind = m.find("kind"); given == nullptr && kind != nullptr) w.settings.emplace_back("kind", *kind);
                    put(std::move(w));
                } else if (m.type == "Dial" && given != nullptr) {
                    GraphNode w{own + m.name, "Dial", {{"value", *given}}, m.line, {}};
                    for (const char* side : {"low", "high"}) if (const std::string* v = m.find(side)) w.settings.emplace_back(side, full(*v, own));
                    put(std::move(w));
                }
            }
            if (result == nullptr) throw GraphError(group->name, "a group needs an Output");
            spread(group->nodes, own);
            put({q.name, "Output", {{"in", "@" + own + result->name}}, q.line, {}});
            open_.pop_back();
        }
    }
};

[[nodiscard]] inline GraphValue make_node(const char* type, const char* wire, GraphValue value); // with default settings

class SolidEvaluator {
public:
    std::size_t made{0U}, reused{0U}; // counters: how many nodes were worked out or taken from the cache

    // `inside`: the name is that of a node in this group. Its inputs are then stand-ins.
    [[nodiscard]] GraphValue value(const SolidGraph& g, const std::string& name, const std::string& inside = "") {
        const FlatGraph flat(g, inside);
        Work work{flat, {}, {}, {}};
        return visit(work, name, "").value;
    }
    [[nodiscard]] SolidPtr solid(const SolidGraph& g, const std::string& name, const std::string& inside = "") {
        const GraphValue v = value(g, name, inside);
        if (const auto* s = std::get_if<SolidPtr>(&v)) return *s;
        return std::get<SolidPtr>(make_node("HandSample", "rock", v)); // a lone rock is shown as a hand sample
    }
    void clear() { cache_.clear(); }
    [[nodiscard]] static std::string trim(float x) { std::ostringstream o; o.precision(7); o << x; return o.str(); }

private:
    struct Done { GraphValue value{}; std::string key{}; };
    struct Work {
        const FlatGraph& graph;
        std::map<std::string, Done> done;
        std::map<std::string, float> dials;
        std::set<std::string> open;
    };
    std::unordered_map<std::string, GraphValue> cache_{};

    [[nodiscard]] float dial(Work& w, const std::string& name, const std::string& from) {
        if (const auto it = w.dials.find(name); it != w.dials.end()) return it->second;
        const GraphNode* n = w.graph.find(name);
        if (n == nullptr || n->type != "Dial") throw GraphError(from, "there is no dial called '" + name + "'");
        if (!w.open.insert(name).second) throw GraphError(name, "the dials form a loop");
        const NodeType* t = find_node_type("Dial");
        float v[3]{};
        for (std::size_t i = 0; i < 3U; ++i) {
            const SettingInfo& s = t->settings[i];
            const std::string* own = n->find(s.name);
            v[i] = number(w, own != nullptr ? *own : s.preset, s.name, name);
        }
        for (const auto& [k, x] : n->settings)
            if (k != "ui" && std::none_of(t->settings.begin(), t->settings.end(), [&key = k](const SettingInfo& s) { return s.name == key; })) throw GraphError(name, "Dial has no setting '" + k + "'");
        if (n->find("low") != nullptr && v[0] < v[1]) throw GraphError(name, "the value must be at least " + trim(v[1]));
        if (n->find("high") != nullptr && v[0] > v[2]) throw GraphError(name, "the value must be at most " + trim(v[2]));
        w.open.erase(name);
        return w.dials[name] = v[0];
    }
    [[nodiscard]] float number(Work& w, const std::string& text, const std::string& setting, const std::string& node) {
        float v = 0.0f;
        try { v = Formula::compile(text, {}, [&](const std::string& d) { return dial(w, d, node); })(nullptr); }
        catch (const FormulaError& e) { throw GraphError(node, "'" + setting + "': " + e.what()); }
        if (!std::isfinite(v)) throw GraphError(node, "'" + setting + "' is not a number");
        return v;
    }
    [[nodiscard]] Done visit(Work& w, const std::string& name, const std::string& from) {
        if (const auto it = w.done.find(name); it != w.done.end()) return it->second;
        const GraphNode* n = w.graph.find(name);
        if (n == nullptr) throw GraphError(from, "there is no node called '" + name + "'");
        const NodeType* t = find_node_type(n->type);
        if (t == nullptr) throw GraphError(name, "unknown node type '" + n->type + "'");
        if (n->type == "Dial") throw GraphError(from.empty() ? name : from, "'" + name + "' is a dial, a number; write $" + name + " in a setting to use it");
        if (!w.open.insert(name).second) throw GraphError(name, "the wires form a loop");
        for (const auto& [k, v] : n->settings)
            if (k != "ui" && std::none_of(t->settings.begin(), t->settings.end(), [&key = k](const SettingInfo& s) { return s.name == key; })) throw GraphError(name, n->type + " has no setting '" + k + "'");
        if (n->type == "Output") { // only passes on what it is given
            const std::string* in = n->find("in");
            if (in == nullptr) throw GraphError(name, "connect something to 'in'");
            if (in->size() < 2U || (*in)[0] != '@' || in->find(',') != std::string::npos) throw GraphError(name, "'in' needs a wire such as @name");
            const Done d = visit(w, in->substr(1), name);
            w.open.erase(name);
            return w.done[name] = d;
        }
        if (n->type == "Input" && !n->missing.empty()) {
            const auto dot = name.rfind('.');
            throw GraphError(n->missing, "connect something to '" + name.substr(dot == std::string::npos ? 0U : dot + 1U) + "'");
        }
        NodeInputs in{};
        std::string key = n->type;
        for (const SettingInfo& s : t->settings) {
            const std::string* own = n->find(s.name);
            const std::string& text = own != nullptr ? *own : s.preset;
            key += "|" + s.name + "=";
            if (s.kind == SettingKind::RockWire || s.kind == SettingKind::SolidWire || s.kind == SettingKind::RockWires || s.kind == SettingKind::SolidWires) {
                if (text.empty()) {
                    if (!s.optional) throw GraphError(name, "connect something to '" + s.name + "'");
                    continue;
                }
                const auto parts = split_list(text);
                if (parts.size() > 1U && (s.kind == SettingKind::RockWire || s.kind == SettingKind::SolidWire)) throw GraphError(name, "'" + s.name + "' takes one wire");
                const bool rock = s.kind == SettingKind::RockWire || s.kind == SettingKind::RockWires;
                for (const auto& p : parts) {
                    if (p.size() < 2U || p[0] != '@') throw GraphError(name, "'" + s.name + "' needs a wire such as @name");
                    const Done d = visit(w, p.substr(1), name);
                    if (std::holds_alternative<RockPtr>(d.value) != rock) throw GraphError(name, "'" + s.name + "' needs a " + (rock ? "rock" : "solid") + ", but " + p.substr(1) + " is a " + (rock ? "solid" : "rock"));
                    in.wires[s.name].push_back(d.value);
                    key += "{" + d.key + "}";
                }
                continue;
            }
            if (s.kind == SettingKind::Choice) {
                if (std::find(s.choices.begin(), s.choices.end(), text) == s.choices.end()) throw GraphError(name, "'" + text + "' is not a choice for '" + s.name + "'");
                in.texts[s.name] = text;
                key += text;
                continue;
            }
            if (s.kind == SettingKind::Formula) {
                key += text;
                try {
                    in.formulas[s.name] = std::make_shared<const Formula>(Formula::compile(text, s.choices, [&](const std::string& d) {
                        const float v = dial(w, d, name);
                        key += ";" + trim(v);
                        return v;
                    }));
                } catch (const FormulaError& e) { throw GraphError(name, "'" + s.name + "': " + e.what()); }
                in.texts[s.name] = text;
                continue;
            }
            std::vector<float> v;
            for (const auto& p : split_list(text)) {
                const float x = number(w, p, s.name, name);
                if (x < s.low || x > s.high) throw GraphError(name, "'" + s.name + "' must lie between " + trim(s.low) + " and " + trim(s.high));
                v.push_back(x);
                key += trim(x) + ",";
            }
            if (v.size() != (s.kind == SettingKind::Color ? 3U : 1U) && s.kind != SettingKind::Numbers) throw GraphError(name, std::string("'") + s.name + "' needs " + (s.kind == SettingKind::Color ? "three numbers" : "one number"));
            in.numbers[s.name] = std::move(v);
        }
        // Long keys of deep graphs are replaced by two hashes
        if (key.size() > 64U) {
            std::uint64_t a = 1469598103934665603ULL, b = 0x9E3779B97F4A7C15ULL;
            for (const char c : key) { a = (a ^ static_cast<unsigned char>(c)) * 1099511628211ULL; b = (b + static_cast<unsigned char>(c)) * 0xD6E8FEB86659FD93ULL; b ^= b >> 32U; }
            key = n->type + ":" + std::to_string(a) + ":" + std::to_string(b);
        }
        Done d{{}, key};
        if (const auto it = cache_.find(key); it != cache_.end()) {
            ++reused;
            d.value = it->second;
        } else {
            ++made;
            try { d.value = t->make(in); }
            catch (const GraphError& e) { throw GraphError(name, e.what()); }
            if (cache_.size() > 512U) cache_.clear();
            cache_[key] = d.value;
        }
        w.open.erase(name);
        w.done[name] = d;
        return d;
    }
};

// ---- building blocks for the nodes ------------------------------------------------------
namespace graph_detail {

[[nodiscard]] inline float deg(float d) noexcept { return d * 0.01745329252f; }
[[nodiscard]] inline std::shared_ptr<Solid> like(const SolidPtr& s) { auto o = std::make_shared<Solid>(*s); o->scene.reset(); o->crystals.clear(); o->whole = true; o->rest.reset(); o->quick = {}; return o; }
// For nodes that only change the surface: the crystals stay where they are
[[nodiscard]] inline std::shared_ptr<Solid> like_with_crystals(const SolidPtr& s) { auto o = like(s); o->crystals = s->crystals; o->whole = s->crystals.empty(); return o; }
inline void add_rocks(Solid& s, const std::vector<RockPtr>& more) {
    for (const auto& r : more) if (std::find(s.rocks.begin(), s.rocks.end(), r) == s.rocks.end()) s.rocks.push_back(r);
}
struct Copy { float angle, scale; Vec3 at, tip; }; // the Around node
[[nodiscard]] inline std::vector<Copy> around_copies(int n, float radius, float chaos, std::uint32_t seed) {
    std::vector<Copy> copies;
    specimen_detail::Random r{pcg_u32(seed ^ 0xA11U)};
    for (int i = 0; i < n; ++i) {
        const float an = 6.2831853f * (static_cast<float>(i) + chaos * r.range(-0.4f, 0.4f)) / static_cast<float>(n), rr = radius * (1.0f + chaos * r.range(-0.35f, 0.35f));
        copies.push_back({an + chaos * r.range(-0.8f, 0.8f), 1.0f + chaos * r.range(-0.45f, 0.35f), {rr * std::cos(an), 0.0f, rr * std::sin(an)}, r.dir() * (0.5f * chaos)});
    }
    return copies;
}
[[nodiscard]] inline float box_distance(Vec3 p, Vec3 lo, Vec3 hi) noexcept {
    const Vec3 c = (lo + hi) * 0.5f, h = (hi - lo) * 0.5f, q{std::abs(p.x - c.x) - h.x, std::abs(p.y - c.y) - h.y, std::abs(p.z - c.z) - h.z};
    const Vec3 o{std::max(q.x, 0.0f), std::max(q.y, 0.0f), std::max(q.z, 0.0f)};
    return length3(o) + std::min(std::max({q.x, q.y, q.z}), 0.0f);
}
[[nodiscard]] inline float smooth_max(float a, float b, float k) noexcept { if (k <= 0.0f) return std::max(a, b); const float h = clamp01(0.5f + 0.5f * (a - b) / k); return b + (a - b) * h + k * h * (1.0f - h); }

// A height for every place on the map, worked out once
struct HeightMap {
    float x0{0.0f}, z0{0.0f}, step{0.5f};
    int nx{0}, nz{0};
    std::vector<float> h{};
    template <class F> HeightMap(float lo_x, float hi_x, float lo_z, float hi_z, float s, F&& f) : x0(lo_x), z0(lo_z), step(s), nx(static_cast<int>((hi_x - lo_x) / s) + 2), nz(static_cast<int>((hi_z - lo_z) / s) + 2), h(static_cast<std::size_t>(nx) * static_cast<std::size_t>(nz)) {
        build_detail::for_slices(nz, std::max(1U, std::thread::hardware_concurrency() / 2U), [&](int z) {
            for (int x = 0; x < nx; ++x) h[static_cast<std::size_t>(x) + static_cast<std::size_t>(nx) * static_cast<std::size_t>(z)] = f(x0 + step * static_cast<float>(x), z0 + step * static_cast<float>(z));
        });
    }
    [[nodiscard]] float operator()(float x, float z) const noexcept {
        const float u = std::clamp((x - x0) / step, 0.0f, static_cast<float>(nx) - 1.001f), v = std::clamp((z - z0) / step, 0.0f, static_cast<float>(nz) - 1.001f);
        const int i = static_cast<int>(u), j = static_cast<int>(v);
        const float a = u - static_cast<float>(i), b = v - static_cast<float>(j);
        const auto g = [&](int q, int w) { return h[static_cast<std::size_t>(q) + static_cast<std::size_t>(nx) * static_cast<std::size_t>(w)]; };
        return (g(i, j) * (1.0f - a) + g(i + 1, j) * a) * (1.0f - b) + (g(i, j + 1) * (1.0f - a) + g(i + 1, j + 1) * a) * b;
    }
};

// A dyke, sill or vein: a sheet through (x, y), wandering a little
struct Sheet {
    Vec3 origin{}, along{}, across{}; // along = up the dip
    float half{0.5f}, up{1.0e5f}, down{1.0e5f}, wander{0.3f};
    std::uint32_t seed{1U};
    // distance to the sheet's wall (< 0 inside); q = coordinates along, across, z
    [[nodiscard]] float operator()(Vec3 p, Vec3& q) const noexcept {
        const Vec3 r = p - origin;
        q = {dot3(r, along), dot3(r, across), r.z};
        q.y += wander * fbm_3d({q.x * 0.09f, 3.0f, q.z * 0.09f}, 3, seed);
        const float tip = std::min(up - q.x, q.x + down); // thins out towards its ends
        const float w = half * (1.0f + 0.25f * fbm_3d({q.x * 0.2f, 9.0f, q.z * 0.2f}, 2, seed + 1U)) * std::sqrt(clamp01(tip / (6.0f * half)));
        return std::max(std::abs(q.y) - w, -tip);
    }
};
} // namespace graph_detail

// ---- the nodes -------------------------------------------------------------------------------
[[nodiscard]] inline const std::vector<NodeType>& node_types() {
    static const std::vector<NodeType> all = [] {
        using namespace graph_detail;
        using K = SettingKind;
        std::vector<NodeType> t;
        const auto number = [](const char* n, const char* d, float lo, float hi, const char* help) { return SettingInfo{n, K::Number, d, lo, hi, {}, help}; };
        const auto list = [](const char* n, const char* d, float lo, float hi, const char* help) { return SettingInfo{n, K::Numbers, d, lo, hi, {}, help}; };
        const auto color = [](const char* n, const char* d, float lo, float hi, const char* help) { return SettingInfo{n, K::Color, d, lo, hi, {}, help}; };
        const auto wire = [](const char* n, K k, const char* help, bool optional = false) { return SettingInfo{n, k, "", 0.0f, 0.0f, {}, help, optional}; };
        const SettingInfo seed = number("seed", "1", 0.0f, 1.0e6f, "another random variation");
        const SettingInfo input = wire("in", K::SolidWire, "the solid to change");
        const auto rock_in = [&](const char* help) { return wire("rock", K::RockWire, help); };

        // Rocks --------------------------------------------------------------------------
        std::vector<std::string> kinds, minerals;
        for (const auto& r : rock_list()) kinds.emplace_back(r.id);
        for (const auto& m : all_specimens()) minerals.emplace_back(m.id);
        t.push_back({"Rock", "Material", "A type of rock with its colour, grain and strength", true,
            {{"kind", K::Choice, "granite", 0.0f, 0.0f, kinds, "which rock"}, number("grain", "1", 0.05f, 100.0f, "size of grains and layers"),
             number("hue", "0", -360.0f, 360.0f, "degrees round the colour wheel"), number("saturation", "1", 0.0f, 4.0f, "0 grey, 1 natural"), number("brightness", "1", 0.0f, 4.0f, "1 natural"), color("tint", "1,1,1", 0.0f, 4.0f, "colour multiplier"),
             number("veining", "0", 0.0f, 1.0f, "mineral veins through the rock"), number("vein_scale", "1.5", 0.05f, 100.0f, "veins per metre"), color("vein_color", "0.8,0.77,0.72", 0.0f, 1.0f, "colour of the veins"),
             number("roughness", "0", -1.0f, 1.0f, "-1 polished, 1 matt"),
             number("hardness", "0", 0.0f, 10.0f, "Mohs; hard rock stands out when the ground erodes; 0 = usual for the rock"), number("brittleness", "-1", -1.0f, 1.0f, "cracks where it is bent; -1 = usual"),
             number("ductile_strength", "-1", -1.0f, 1.0f, "resistance to flowing: weak rock smears along faults and thickens in folds; -1 = usual"), seed},
            [](const NodeInputs& in) -> GraphValue {
                auto s = std::make_shared<RockStyle>(rock_style(find_rock(in.texts.at("kind"))->kind));
                s->grain = in.num("grain"); s->hue = in.num("hue"); s->saturation = in.num("saturation"); s->brightness = in.num("brightness"); s->tint = in.color("tint");
                s->veining = in.num("veining"); s->vein_scale = in.num("vein_scale"); s->vein_color = in.color("vein_color"); s->roughness = in.num("roughness"); s->seed = in.seed();
                if (in.num("hardness") > 0.0f) s->hardness = in.num("hardness");
                if (in.num("brittleness") >= 0.0f) s->brittleness = in.num("brittleness");
                if (in.num("ductile_strength") >= 0.0f) s->ductile_strength = in.num("ductile_strength");
                return RockPtr(s);
            }});

        // Ground ----------------------------------------------------------------------------
        t.push_back({"Beds", "Ground", "Layers laid down one on another, oldest first", false,
            {wire("rocks", K::RockWires, "rocks from the bottom up"), list("thickness", "3", 0.01f, 1000.0f, "metres, one for each rock (the last value repeats)"), number("base", "0", -1000.0f, 1000.0f, "height of the lowest layer's foot; the first rock continues below"),
             number("uneven", "0.15", 0.0f, 1.0f, "how much layers swell and thin"), {"repeat", K::Choice, "no", 0.0f, 0.0f, {"no", "yes"}, "start again above the last layer"}, seed},
            [](const NodeInputs& in) -> GraphValue {
                auto s = std::make_shared<Solid>();
                std::vector<RockPtr> rocks;
                for (const auto& w : in.wires.at("rocks")) rocks.push_back(std::get<RockPtr>(w));
                std::vector<float> tops;
                float y = in.num("base");
                const auto& th = in.numbers.at("thickness");
                for (std::size_t i = 0; i < rocks.size(); ++i) tops.push_back(y += th[std::min(i, th.size() - 1U)]);
                const float base = in.num("base"), total = y - base, uneven = in.num("uneven");
                const bool repeat = in.texts.at("repeat") == "yes";
                const std::uint32_t sd = in.seed();
                add_rocks(*s, rocks);
                s->at = [=](Vec3 p) {
                    Matter m{};
                    m.local = p;
                    m.local.y += uneven * 1.1f * fbm_3d({p.x * 0.035f, p.y * 0.05f, p.z * 0.035f}, 3, sd) + uneven * 0.12f * fbm_3d(p * 0.7f, 2, sd + 1U);
                    float h = m.local.y;
                    m.distance = repeat ? -1.0e3f : h - tops.back();
                    if (repeat) h = base + (h - base - total * std::floor((h - base) / total));
                    std::size_t i = 0;
                    while (i + 1U < tops.size() && h > tops[i]) ++i;
                    m.rock = rocks[i].get();
                    return m;
                };
                return SolidPtr(s);
            }});
        t.push_back({"Bury", "Ground", "Deep burial: heat and pressure turn rocks into slate, schist, gneiss, marble and quartzite", false,
            {input, number("grade", "0.5", 0.0f, 1.0f, "0.2 slate, 0.5 schist, 0.8 gneiss"), number("deeper", "0", -0.1f, 0.1f, "more grade per metre of depth"), number("level", "0", -1000.0f, 1000.0f, "height where grade applies")},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                auto s = like(a);
                const float grade = in.num("grade"), deeper = in.num("deeper"), level = in.num("level");
                s->at = [=](Vec3 p) { Matter m = a->at(p); m.grade = std::max(m.grade, clamp01(grade + deeper * (level - p.y))); return m; };
                s->quick = [a](Vec3 p) { return a->distance(p); };
                return SolidPtr(s);
            }});
        t.push_back({"Fold", "Ground", "Squeeze layers into arches and troughs", false,
            {input, number("height", "5", 0.0f, 200.0f, "metres from middle to crest"), number("wavelength", "50", 1.0f, 5000.0f, "metres from crest to crest"), number("shift", "0", -5000.0f, 5000.0f, "moves the crests sideways"),
             number("direction", "0", -180.0f, 180.0f, "degrees; 0 = arches run away from you"), number("lean", "0", -2.0f, 2.0f, "tilts the folds over"), number("sharp", "0", 0.0f, 1.0f, "0 round .. 1 sharp hinges"), number("irregular", "0.3", 0.0f, 1.0f, "breaks the symmetry"), seed},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                auto s = like(a);
                const float h = in.num("height"), k = 6.2831853f / in.num("wavelength"), shift = in.num("shift"), lean = in.num("lean"), sharp = in.num("sharp"), wild = in.num("irregular"), dir = deg(in.num("direction"));
                const std::uint32_t sd = in.seed();
                const auto unfold = [=](Vec3 p, float& c) {
                    const float x = p.x * std::cos(dir) + p.z * std::sin(dir) - lean * p.y - shift;
                    const float ph = k * x + wild * 0.9f * fbm_3d({x * 0.35f * k, p.z * 0.15f * k, 0.0f}, 2, sd);
                    c = std::cos(ph);
                    const float pointed = 1.0f - 2.0f * std::acos(std::clamp(c, -1.0f, 1.0f)) / 3.14159265f;
                    const float wave = c + (pointed - c) * sharp;
                    return Vec3{p.x, p.y - h * wave * (1.0f + 0.25f * wild * fbm_3d({x * 0.2f * k, 5.0f, p.z * 0.2f * k}, 2, sd + 1U)), p.z};
                };
                s->quick = [=](Vec3 p) { float c = 0.0f; return a->distance(unfold(p, c)); };
                s->at = [=](Vec3 p) {
                    float c = 0.0f;
                    Matter m = a->at(unfold(p, c));
                    m.strain = std::min(1.0f, m.strain + std::min(1.0f, 0.9f * h * k) * std::pow(std::abs(c), 3.0f));
                    return m;
                };
                return SolidPtr(s);
            }});
        t.push_back({"Tilt", "Ground", "Tip everything over", false,
            {input, number("degrees", "15", -180.0f, 180.0f, "positive: left side up"), number("direction", "0", -180.0f, 180.0f, "degrees on the map"), number("x", "0", -5000.0f, 5000.0f, "turning point"), number("y", "0", -5000.0f, 5000.0f, "turning point")},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                auto s = like(a);
                const float an = deg(in.num("degrees")), d = deg(in.num("direction"));
                const Vec3 axis{std::sin(d), 0.0f, std::cos(d)}, o{in.num("x"), in.num("y"), 0.0f};
                s->at = [=](Vec3 p) { return a->at(o + control_detail::turn(p - o, axis, an)); };
                s->quick = [=](Vec3 p) { return a->distance(o + control_detail::turn(p - o, axis, an)); };
                return SolidPtr(s);
            }});
        t.push_back({"Fault", "Ground", "Break the ground and slide one side down (normal) or up (reverse)", false,
            {input, wire("breccia", K::RockWire, "crushed rock in the fault zone", true), number("x", "0", -5000.0f, 5000.0f, "where it meets height 0"), number("dip", "65", 15.0f, 90.0f, "degrees; it slopes down to the right"),
             number("throw", "5", -1000.0f, 1000.0f, "metres the right side drops; negative = pushed up"), number("width", "0.4", 0.0f, 50.0f, "half width of the crushed zone"), number("drag", "3", 0.0f, 100.0f, "width over which layers bend into the fault"), seed},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                const RockPtr b = in.rock("breccia");
                auto s = like(a);
                if (b) add_rocks(*s, {b});
                const float d = deg(in.num("dip")), thr = in.num("throw"), w = in.num("width"), drag = in.num("drag");
                const Vec3 o{in.num("x"), 0.0f, 0.0f}, n{std::sin(d), std::cos(d), 0.0f}, slip = Vec3{std::cos(d), -std::sin(d), 0.0f} * (thr / std::sin(d));
                const std::uint32_t sd = in.seed();
                s->at = [=](Vec3 p) {
                    const float q = dot3(p - o, n) + 0.5f * fbm_3d({p.y * 0.10f, p.z * 0.10f, 2.0f}, 3, sd);
                    Vec3 r = q > 0.0f ? p - slip : p;
                    Matter m = a->at(r);
                    if (drag > 0.0f && std::abs(q) < 4.0f * drag) { // weak rock smears more
                        const float soft = m.rock != nullptr ? 1.0f - m.rock->ductile_strength : 0.3f;
                        const float pull = 0.5f * thr * std::exp(-std::abs(q) / drag) * (0.25f + soft);
                        m = a->at({r.x, r.y + (q > 0.0f ? -pull : pull), r.z});
                    }
                    m.strain = std::min(1.0f, m.strain + 0.8f * std::exp(-std::abs(q) / std::max(0.3f, 3.0f * w)));
                    if (b && std::abs(q) < w * (1.0f + 0.7f * fbm_3d(p * 0.45f, 3, sd + 1U))) { m.rock = b.get(); m.local = p; m.heat = m.grade = m.chill = 0.0f; m.look = nullptr; }
                    return m;
                };
                s->quick = [=](Vec3 p) { return a->distance(dot3(p - o, n) + 0.5f * fbm_3d({p.y * 0.10f, p.z * 0.10f, 2.0f}, 3, sd) > 0.0f ? p - slip : p); };
                return SolidPtr(s);
            }});
        t.push_back({"Intrusion", "Ground", "A body of molten rock that rose, cooled and baked its surroundings", false,
            {input, rock_in("the rock it cooled to"), number("x", "0", -5000.0f, 5000.0f, "centre"), number("y", "-25", -5000.0f, 5000.0f, "centre"), number("z", "0", -5000.0f, 5000.0f, "centre"), number("width", "40", 0.1f, 5000.0f, "metres"), number("height", "40", 0.1f, 5000.0f, "metres"),
             number("depth", "60", 0.1f, 5000.0f, "metres, away from you"), number("lumpy", "0.35", 0.0f, 1.0f, "uneven roof"), number("fingers", "0.5", 0.0f, 1.0f, "thin offshoots into the rock around it"), number("halo", "5", 0.0f, 500.0f, "metres of baked rock"), seed},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                const RockPtr b = in.rock("rock");
                auto s = like(a);
                add_rocks(*s, {b});
                const Vec3 c{in.num("x"), in.num("y"), in.num("z")}, r{0.5f * in.num("width"), 0.5f * in.num("height"), 0.5f * in.num("depth")};
                const float small = std::min({r.x, r.y, r.z}), lumpy = in.num("lumpy"), fingers = in.num("fingers"), halo = in.num("halo");
                const std::uint32_t sd = in.seed();
                s->at = [=](Vec3 p) {
                    Matter m = a->at(p);
                    const Vec3 q{(p.x - c.x) / r.x, (p.y - c.y) / r.y, (p.z - c.z) / r.z};
                    const float len = length3(q);
                    float d = (len - 1.0f) * small * (0.4f + 0.6f * std::min(1.0f, len));
                    if (d > 6.0f * halo + 0.8f * small) return m;
                    d += small * lumpy * (0.55f * fbm_3d((p - c) * (1.4f / small), 4, sd));
                    if (fingers > 0.0f && d > 0.0f && d < 0.45f * small) { // offshoots follow wandering cracks and thin out
                        const float crack = std::abs(fbm_3d(p * (2.6f / small) + Vec3{7.0f, 0.0f, 3.0f}, 4, sd + 5U)) * small * 0.55f;
                        d = std::min(d, std::max(crack - 0.075f * small * fingers * std::pow(1.0f - d / (0.45f * small), 2.0f), 0.0f) + (crack < 0.075f * small * fingers * std::pow(1.0f - d / (0.45f * small), 2.0f) ? -0.01f : 0.0f));
                    }
                    if (d < 0.0f) { m.rock = b.get(); m.local = p; m.heat = m.grade = m.strain = 0.0f; m.chill = 0.8f * std::exp(d / (0.06f * small)); m.look = nullptr; }
                    else if (halo > 0.0f) m.heat = std::max(m.heat, std::exp(-0.85f * d / halo));
                    return m;
                };
                s->quick = [a](Vec3 p) { return a->distance(p); };
                return SolidPtr(s);
            }});
        t.push_back({"Sheet", "Ground", "A dyke (steep), sill (flat) or vein: a sheet that filled a crack, with quickly cooled edges", false,
            {input, rock_in("the rock it cooled to"), number("x", "0", -5000.0f, 5000.0f, "a point on it"), number("y", "0", -5000.0f, 5000.0f, "a point on it"), number("dip", "85", -90.0f, 90.0f, "degrees from level; 90 upright, 0 flat"), number("width", "1.5", 0.001f, 500.0f, "metres"),
             number("up", "10000", 0.0f, 10000.0f, "length up the slope from the point"), number("down", "10000", 0.0f, 10000.0f, "length down the slope"), number("wander", "0.4", 0.0f, 20.0f, "metres it strays"), number("halo", "0.6", 0.0f, 100.0f, "metres of baked rock"), seed},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                const RockPtr b = in.rock("rock");
                auto s = like(a);
                add_rocks(*s, {b});
                const float d = deg(in.num("dip")), halo = in.num("halo");
                const graph_detail::Sheet sheet{{in.num("x"), in.num("y"), 0.0f}, {std::cos(d), std::sin(d), 0.0f}, {-std::sin(d), std::cos(d), 0.0f}, 0.5f * in.num("width"), in.num("up"), in.num("down"), in.num("wander"), in.seed()};
                s->at = [=](Vec3 p) {
                    Matter m = a->at(p);
                    Vec3 q{};
                    const float w = sheet(p, q);
                    if (w < 0.0f) { m.rock = b.get(); m.local = q; m.heat = m.grade = m.strain = 0.0f; m.chill = std::exp(w / (0.12f * sheet.half)); m.look = nullptr; }
                    else if (halo > 0.0f && w < 8.0f * halo) m.heat = std::max(m.heat, std::exp(-0.85f * w / halo));
                    return m;
                };
                s->quick = [a](Vec3 p) { return a->distance(p); };
                return SolidPtr(s);
            }});
        t.push_back({"Veins", "Ground", "A swarm of thin veins, such as quartz, filling cracks", false,
            {input, rock_in("what fills them"), number("spacing", "4", 0.01f, 1000.0f, "metres between veins"), number("width", "0.15", 0.0005f, 50.0f, "metres"), number("dip", "70", -90.0f, 90.0f, "degrees"), number("amount", "0.4", 0.0f, 1.0f, "share of cracks that are filled"), seed},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                const RockPtr b = in.rock("rock");
                auto s = like(a);
                add_rocks(*s, {b});
                const float d = deg(in.num("dip")), gap = in.num("spacing"), w = 0.5f * in.num("width"), amount = in.num("amount");
                const Vec3 n{-std::sin(d), std::cos(d), 0.0f};
                const std::uint32_t sd = in.seed();
                s->at = [=](Vec3 p) {
                    Matter m = a->at(p);
                    const float q = dot3(p, n) / gap + 0.35f * fbm_3d(p * (0.45f / gap), 3, sd), i = std::floor(q + 0.5f);
                    const float here = fbm_3d({p.x * 0.5f / gap, p.y * 0.5f / gap, i * 7.3f + p.z * 0.5f / gap}, 2, sd + 1U) + amount - 0.5f;
                    if (here > 0.0f && std::abs(q - i) * gap < w * std::min(1.0f, 4.0f * here)) { m.rock = b.get(); m.local = p; m.heat = m.grade = m.strain = m.chill = 0.0f; m.look = nullptr; }
                    return m;
                };
                s->quick = [a](Vec3 p) { return a->distance(p); };
                return SolidPtr(s);
            }});
        t.push_back({"Erode", "Ground", "Wear the ground down to a surface; hard rock stands out", false,
            {input, number("height", "10", -5000.0f, 5000.0f, "average height left"), number("relief", "2", 0.0f, 1000.0f, "metres of hills"), number("wavelength", "40", 0.5f, 5000.0f, "size of the hills"), number("slope", "0", -2.0f, 2.0f, "metres up per metre to the right"), number("hard_relief", "0", 0.0f, 100.0f, "metres that hard rock stands above soft"),
             number("valley_depth", "0", 0.0f, 1000.0f, "a river valley"), number("valley_x", "0", -5000.0f, 5000.0f, "its middle"), number("valley_width", "15", 0.5f, 5000.0f, "metres"), number("extent", "90", 1.0f, 2000.0f, "half size of the area worked out"), seed},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                auto s = like(a);
                const float h = in.num("height"), relief = in.num("relief"), k = 1.0f / in.num("wavelength"), slope = in.num("slope"), hard = in.num("hard_relief"), vd = in.num("valley_depth"), vx = in.num("valley_x"), vw = in.num("valley_width"), e = in.num("extent");
                const std::uint32_t sd = in.seed();
                const auto surface = [=](float x, float z) {
                    const float mid = vx + 0.35f * vw * std::sin(z * 1.6f / vw), v = (x - mid) / vw;
                    return h + slope * x + relief * 1.6f * fbm_3d({x * k, 0.0f, z * k}, 5, sd) - vd * std::exp(-2.5f * v * v);
                };
                const auto map = std::make_shared<const HeightMap>(-e, e, -e, e, std::max(0.35f, e / 260.0f), [=](float x, float z) {
                    const float y = surface(x, z);
                    if (hard <= 0.0f) return y;
                    float sum = 0.0f;
                    for (int i = -2; i <= 2; ++i) {
                        const Matter m = a->at({x + 0.35f * static_cast<float>(i), y, z});
                        const float mohs = m.rock != nullptr ? rock_info(metamorphosed(m.rock->kind, m.heat, m.grade)).hardness + (m.rock->hardness - rock_info(m.rock->kind).hardness) : 5.0f;
                        sum += 0.2f * std::clamp((mohs - 4.5f) / 2.5f, -1.0f, 1.0f);
                    }
                    return y + 0.5f * hard * sum;
                });
                s->at = [=](Vec3 p) { Matter m = a->at(p); m.distance = std::max(m.distance, 0.8f * (p.y - (*map)(p.x, p.z))); return m; };
                s->quick = [=](Vec3 p) { const float g = 0.8f * (p.y - (*map)(p.x, p.z)); return g > 0.0f ? g : std::max(a->distance(p), g); };
                return SolidPtr(s);
            }});
        t.push_back({"Cover", "Ground", "Lay new ground over an eroded surface: the join is an unconformity", false,
            {wire("under", K::SolidWire, "the older ground"), wire("over", K::SolidWire, "the younger ground")},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("under"), b = in.solid("over");
                auto s = like(a);
                add_rocks(*s, b->rocks);
                s->steady = a->steady && b->steady;
                s->at = [=](Vec3 p) {
                    Matter m = a->at(p);
                    if (m.distance < 0.0f) return m;
                    Matter o = b->at(p);
                    o.distance = o.distance < 0.0f ? -std::min(-o.distance, std::max(m.distance, 0.01f)) : std::min(o.distance, m.distance);
                    return o;
                };
                s->quick = [=](Vec3 p) {
                    const float m = a->distance(p);
                    if (m < 0.0f) return m;
                    const float o = b->distance(p);
                    return o < 0.0f ? -std::min(-o, std::max(m, 0.01f)) : std::min(o, m);
                };
                return SolidPtr(s);
            }});
        t.push_back({"Section", "Cut", "Cut a block out of the ground, with a notch so the inside shows on more sides", false,
            {input, number("x", "0", -5000.0f, 5000.0f, "centre"), number("bottom", "-20", -5000.0f, 5000.0f, "height of the base"), number("top", "30", -5000.0f, 5000.0f, "highest point kept"), number("width", "100", 0.01f, 5000.0f, "metres"), number("depth", "30", 0.01f, 5000.0f, "metres, away from you"),
             number("notch_width", "0", 0.0f, 5000.0f, "cut out of the front right corner"), number("notch_depth", "0", 0.0f, 5000.0f, "cut out of the front right corner"), number("notch_bottom", "0", -5000.0f, 5000.0f, "floor of the notch")},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                auto s = like(a);
                const float x = in.num("x"), w = 0.5f * in.num("width"), d = 0.5f * in.num("depth"), nw = in.num("notch_width"), nd = in.num("notch_depth"), nb = in.num("notch_bottom");
                if (in.num("top") <= in.num("bottom")) throw GraphError("", "top must be higher than bottom");
                s->min = {x - w, in.num("bottom"), -d};
                s->max = {x + w, in.num("top"), d};
                s->bounded = true;
                s->detail = std::max({2.0f * w, s->max.y - s->min.y, 2.0f * d}) / 400.0f;
                const Vec3 lo = s->min, hi = s->max;
                s->at = [=](Vec3 p) {
                    float box = box_distance(p, lo, hi);
                    if (nw > 0.0f && nd > 0.0f) box = std::max(box, -box_distance(p, {hi.x - nw, nb, hi.z - nd}, hi + Vec3{1.0e3f, 1.0e3f, 1.0e3f}));
                    Matter m = a->at(p);
                    m.distance = std::max(m.distance, box);
                    return m;
                };
                s->quick = [=](Vec3 p) {
                    float box = box_distance(p, lo, hi);
                    if (nw > 0.0f && nd > 0.0f) box = std::max(box, -box_distance(p, {hi.x - nw, nb, hi.z - nd}, hi + Vec3{1.0e3f, 1.0e3f, 1.0e3f}));
                    return box > 0.0f ? box : std::max(a->distance(p), box);
                };
                return SolidPtr(s);
            }});
        t.push_back({"DrillCore", "Cut", "Drill a hole and lay the core out in a wooden box, as geologists do", false,
            {input, number("x", "0", -5000.0f, 5000.0f, "where to drill"), number("z", "0", -5000.0f, 5000.0f, "where to drill"), list("heights", "10,5,0,-5", -5000.0f, 5000.0f, "height at the top of each row"), number("run", "1.5", 0.1f, 100.0f, "metres of core in a row"), number("diameter", "0.085", 0.005f, 10.0f, "85 mm is a common size"),
             wire("tray", K::RockWire, "what the box is made of", true), seed},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                const RockPtr tray = in.rock("tray");
                auto s = like(a);
                s->rocks = a->rocks;
                s->steady = true;
                const auto rows = in.numbers.at("heights");
                const float run = in.num("run"), r = 0.5f * in.num("diameter"), pitch = 2.45f * r, n = static_cast<float>(rows.size()), hx = in.num("x"), hz = in.num("z");
                const std::uint32_t sd = in.seed();
                const float hy = 0.5f * n * pitch, wall = 0.35f * r;
                s->min = {-0.5f * run - 2.5f * r, -hy - 1.5f * r, -1.5f * r};
                s->max = {0.5f * run + 2.5f * r, hy + 1.5f * r, 1.3f * r};
                s->bounded = true;
                s->detail = run / 450.0f;
                // Along each row: how easily the core snaps, and where the drill met air
                struct Log { float snap, air; };
                const int steps = static_cast<int>(run / 0.004f) + 2;
                auto log = std::make_shared<std::vector<Log>>();
                for (const float top : rows)
                    for (int i = 0; i < steps; ++i) {
                        const Matter m = a->at({hx, top - 0.004f * static_cast<float>(i), hz});
                        log->push_back({0.16f + 0.35f * (m.rock != nullptr ? 1.0f - m.rock->brittleness : 0.5f), m.distance > 0.0f ? 1.0f : 0.0f});
                    }
                const auto body = [=](Vec3 p, bool& in_tray) { // rows run left to right, the first at the top; the box lies behind (z < 0)
                    const float row = std::clamp(std::floor((hy - p.y) / pitch), 0.0f, n - 1.0f), yc = hy - (row + 0.5f) * pitch, u = p.x + 0.5f * run;
                    const Vec3 c{0.0f, p.y - yc, p.z};
                    float d = std::max(std::sqrt(c.y * c.y + c.z * c.z) - r, std::max(-u, u - run));
                    const Log here = (*log)[static_cast<std::size_t>(row) * static_cast<std::size_t>(steps) + static_cast<std::size_t>(std::clamp(static_cast<int>(u / 0.004f + 0.5f), 0, steps - 1))];
                    // The core snaps into pieces, brittle rock into more
                    const float snap = here.snap, q = u / 0.23f + 5.0f * row;
                    const int i = static_cast<int>(std::floor(q + 0.5f));
                    const float at = (static_cast<float>(i) + 0.5f * (rock_detail::unit(i, 21, sd) - 0.5f) - 5.0f * row) * 0.23f, lean = (rock_detail::unit(i, 22, sd) - 0.5f) * 0.9f;
                    if (rock_detail::unit(i, 23, sd) > snap) d = std::max(d, 0.0016f - std::abs(u - at - lean * c.y - 0.004f * fbm_3d(p * 60.0f, 2, sd)));
                    if (here.air > 0.0f) d = std::max(d, 0.002f); // drilled through air
                    in_tray = false;
                    if (tray) {
                        const Vec3 lo{-0.5f * run - 2.0f * r, -hy - r, -1.4f * r}, hi{-lo.x, -lo.y, 0.25f * r};
                        float t2 = box_distance(p, lo, hi);
                        t2 = std::max(t2, -box_distance(p, {-0.5f * run - 0.4f * r, yc - 0.5f * pitch + 0.5f * wall, -1.05f * r}, {0.5f * run + 0.4f * r, yc + 0.5f * pitch - 0.5f * wall, 10.0f * r}));
                        if (t2 < d) { d = t2; in_tray = true; }
                    }
                    return d;
                };
                s->quick = [body](Vec3 p) { bool t2 = false; return body(p, t2); };
                s->at = [=](Vec3 p) {
                    bool in_tray = false;
                    const float d = body(p, in_tray), row = std::clamp(std::floor((hy - p.y) / pitch), 0.0f, n - 1.0f), yc = hy - (row + 0.5f) * pitch, u = p.x + 0.5f * run;
                    Matter m{};
                    if (in_tray) { m.rock = tray.get(); m.local = p; }
                    else m = a->at({hx + p.z, rows[static_cast<std::size_t>(row)] - u, hz + p.y - yc});
                    m.distance = d;
                    return m;
                };
                return SolidPtr(s);
            }});

        // Free shapes ---------------------------------------------------------------------------
        t.push_back({"HandSample", "Shape", "A broken piece of rock with one sawn face, as in a teaching collection", false,
            {rock_in("which rock"), number("size", "0.12", 0.001f, 100.0f, "metres across"), number("heat", "0", 0.0f, 1.0f, "baked by an intrusion"), number("grade", "0", 0.0f, 1.0f, "buried"), number("symmetry", "0", 0.0f, 1.0f, "0 irregular .. 1 even block"), number("tilt", "20", -90.0f, 90.0f, "degrees its layers slope"), seed},
            [](const NodeInputs& in) -> GraphValue {
                const RockPtr b = in.rock("rock");
                auto s = std::make_shared<Solid>();
                add_rocks(*s, {b});
                const float size = in.num("size"), heat = in.num("heat"), grade = in.num("grade"), sym = in.num("symmetry"), tilt = deg(in.num("tilt"));
                const std::uint32_t sd = in.seed();
                std::vector<std::pair<Vec3, float>> cuts;
                specimen_detail::Random r{pcg_u32(sd * 31U + 7U)};
                for (int i = 0; i < 16; ++i) {
                    Vec3 n = specimen_detail::Random{pcg_u32(static_cast<std::uint32_t>(i) * 77U + 5U)}.dir();
                    n = normalize3(lerp3(normalize3(n + r.dir() * 0.7f), n, sym));
                    cuts.push_back({n, 0.5f * size * (0.86f + (1.0f - sym) * r.range(-0.20f, 0.14f)) * (std::abs(n.y) > 0.6f ? 0.80f : 1.0f)});
                }
                cuts.push_back({normalize3({0.10f, 0.22f, 1.0f}), 0.17f * size}); // sawn
                // Hard, brittle rock keeps sharp edges; soft rock wears round
                const float wear = clamp01((7.5f - b->hardness) / 6.0f), round = size * (0.012f + 0.09f * wear), bumps = size * (0.010f + 0.018f * (1.0f - b->brittleness));
                s->min = Vec3{-0.62f, -0.55f, -0.62f} * size;
                s->max = Vec3{0.62f, 0.55f, 0.45f} * size;
                s->bounded = true;
                s->detail = size / 110.0f;
                const std::size_t sawn = cuts.size() - 1U;
                s->at = [=](Vec3 p) {
                    float d = -1.0e6f;
                    for (std::size_t i = 0; i < sawn; ++i) d = smooth_max(d, dot3(p, cuts[i].first) - cuts[i].second, round);
                    d = smooth_max(d, length3(p) - 0.54f * size, round);
                    d += bumps * fbm_3d(p * (7.0f / size), 4, sd);
                    d = std::max(d, dot3(p, cuts[sawn].first) - cuts[sawn].second);
                    Matter m{};
                    m.distance = d;
                    m.rock = b.get();
                    m.heat = heat;
                    m.grade = grade;
                    m.local = control_detail::turn(p, {0.0f, 0.0f, 1.0f}, tilt) + hash3f(static_cast<int>(sd), 5, 9, 3U) * 40.0f;
                    return m;
                };
                return SolidPtr(s);
            }});
        t.push_back({"Block", "Shape", "A box", false, {rock_in("what it is made of"), color("size", "1,1,1", 0.001f, 1000.0f, "metres: width, height, depth"), number("round", "0.03", 0.0f, 100.0f, "edge radius, metres")},
            [](const NodeInputs& in) -> GraphValue {
                const RockPtr b = in.rock("rock");
                auto s = std::make_shared<Solid>();
                add_rocks(*s, {b});
                const Vec3 h = in.color("size") * 0.5f;
                const float r = std::min({in.num("round"), h.x, h.y, h.z});
                s->min = h * -1.0f; s->max = h; s->bounded = true; s->detail = 2.0f * std::max({h.x, h.y, h.z}) / 100.0f;
                s->at = [=](Vec3 p) { Matter m{}; m.distance = box_distance(p, (h - Vec3{r, r, r}) * -1.0f, h - Vec3{r, r, r}) - r; m.rock = b.get(); m.local = p; return m; };
                return SolidPtr(s);
            }});
        t.push_back({"Ball", "Shape", "A ball", false, {rock_in("what it is made of"), number("size", "1", 0.001f, 1000.0f, "metres across")},
            [](const NodeInputs& in) -> GraphValue {
                const RockPtr b = in.rock("rock");
                auto s = std::make_shared<Solid>();
                add_rocks(*s, {b});
                const float r = 0.5f * in.num("size");
                s->min = {-r, -r, -r}; s->max = {r, r, r}; s->bounded = true; s->detail = r / 50.0f;
                s->at = [=](Vec3 p) { Matter m{}; m.distance = length3(p) - r; m.rock = b.get(); m.local = p; return m; };
                return SolidPtr(s);
            }});
        t.push_back({"Snowflake", "Shape", "A snow crystal grown from a seed by ice physics; the same dials give the same crystal", false,
            {number("humidity", "0.75", 0.0f, 1.0f, "spare water vapour: low grows plain plates, high grows feathery arms"),
             number("temperature", "-15", -30.0f, -1.0f, "degrees C: about -15 grows stars and ferns, -6 needles and columns"),
             number("growth", "0.8", 0.05f, 1.0f, "how far it has grown from the seed"),
             number("imperfections", "0.15", 0.0f, 1.0f, "uneven air: 0 is perfectly six-fold, more makes each arm its own"),
             number("flutter", "0.3", 0.0f, 1.0f, "changes in the air that every arm meets alike: ridges and side branches"),
             number("facets", "1", 0.0f, 1.5f, "how strongly it keeps flat faces and straight arms"),
             number("thickness", "0.35", 0.1f, 1.0f, "a plate squeezed flatter than it grew; 1 = as grown"),
             number("ridges", "0.45", 0.0f, 1.0f, "raised ribs down the arms and rings from each spell of richer air"),
             number("lean", "0.25", 0.0f, 0.9f, "how much less vapour one face meets than the other: 0 makes both faces alike"),
             number("second", "0", 0.0f, 1.0f, "a second plate this wide on a short stem above the first; 0 = one plate"),
             number("turn", "30", 0.0f, 60.0f, "degrees the second plate is turned; 30 gives twelve arms"),
             number("rime", "0", 0.0f, 1.0f, "frozen cloud droplets stuck to it"),
             color("backdrop", "0.16,0.30,0.62", 0.0f, 4.0f, "behind the crystal in the film picture; black gives a dark-field picture"),
             number("gem", "0", 0.0f, 1.0f, "1 = gem shot: on velvet of the backdrop's colour, coloured lamps, caustics"),
             number("fire", "0.5", 0.0f, 1.0f, "gem shot: how far the light splits into colours; real ice splits very little"),
             number("change_at", "0", 0.0f, 1.0f, "0 never; otherwise the weather changes at this share of the growth"),
             number("later_temperature", "-15", -30.0f, -1.0f, "temperature after the change"), number("later_humidity", "0.75", 0.0f, 1.0f, "humidity after the change"),
             number("detail", "320", 64.0f, 400.0f, "grid cells across: finer arms, longer to grow"),
             number("size", "0.15", 0.001f, 100.0f, "metres across, for looking at"), color("tint", "1,1,1", 0.0f, 2.0f, "colour of the ice"), seed},
            [](const NodeInputs& in) -> GraphValue {
                dve::cryo::SnowflakeDials d{};
                d.humidity = in.num("humidity"); d.temperature_c = in.num("temperature"); d.growth = in.num("growth"); d.lean = in.num("lean"); d.imperfections = in.num("imperfections");
                d.flutter = in.num("flutter"); d.facets = in.num("facets"); d.change_at = in.num("change_at");
                d.later_temperature_c = in.num("later_temperature"); d.later_humidity = in.num("later_humidity");
                d.detail = static_cast<int>(in.num("detail")); d.seed = in.seed();
                const auto grown = dve::cryo::grown_snowflake(d);
                auto shaped = std::make_shared<const dve::cryo::SnowflakeField>(dve::cryo::shaped_snowflake(*grown, in.num("thickness"), in.num("ridges"), d.seed, in.num("rime"), in.num("second"), in.num("turn")));
                auto flake = snowflake_solid(std::move(shaped), in.num("size"), in.color("tint"));
                flake->ice_backdrop = in.color("backdrop");
                flake->ice_gem = in.num("gem") >= 0.5f;
                flake->ice_fire = in.num("fire");
                return SolidPtr(flake);
            }});
        { // every dial of the mineral specimens
            NodeType m{"Mineral", "Shape", "One of the mineral specimens with all its dials", false, {{"specimen", K::Choice, "azurite", 0.0f, 0.0f, minerals, "which one"}, number("size", "0.15", 0.001f, 100.0f, "metres across, about")}, {}};
            const SpecimenControls d{};
            for (const auto& c : control_list()) {
                const std::string n = c.name;
                const auto v3 = [](Vec3 v) { return SolidEvaluator::trim(v.x) + "," + SolidEvaluator::trim(v.y) + "," + SolidEvaluator::trim(v.z); };
                const std::string preset = n == "vein_color" ? v3(d.vein_color) : n == "emission_color" ? v3(d.emission_color) : n == "inclusion_color" ? v3(d.inclusion_color) : n == "tint" ? "1,1,1" : n == "rotation" ? "0,0,0" : n == "vein_scale" ? "3" : n == "vein_width" ? "0.06"
                    : (n == "seed" || n == "growth" || n == "elongation" || n == "saturation" || n == "brightness" || n == "radiance" || n == "ductile_strength" || n == "flaw_size") ? "1" : "0";
                m.settings.push_back({n, c.is_vector ? K::Color : K::Number, preset, c.low, n == "seed" ? 1.0e6f : c.high, {}, c.help});
            }
            m.make = [](const NodeInputs& in) -> GraphValue {
                SpecimenControls c{};
                for (const auto& k : control_list()) {
                    const auto& v = in.numbers.find(std::string_view(k.name))->second;
                    std::string text = SolidEvaluator::trim(v[0]);
                    for (std::size_t i = 1; i < v.size(); ++i) text += "," + SolidEvaluator::trim(v[i]);
                    if (!set_control(c, k.name, text)) throw GraphError("", std::string("cannot use ") + k.name + "=" + text);
                }
                auto s = std::make_shared<Solid>();
                for (const auto& maker : all_specimens()) if (in.texts.at("specimen") == maker.id) s->scene = std::make_shared<const SpecimenScene>(make_specimen(maker, c));
                const auto shape = std::make_shared<const ProceduralShape>(specimen_shape(*s->scene));
                const float k = in.num("size") / 2.4f; // specimens are about 2.4 units across
                const Vec3 mid = (shape->min + shape->max) * 0.5f;
                const auto look = std::make_shared<const LookFn>([shape, k, mid](Vec3 p, Vec3 n) { return shape->look(p * (1.0f / k) + mid, n); });
                s->min = (shape->min - mid) * k; s->max = (shape->max - mid) * k; s->bounded = true; s->detail = shape->detail_m * k;
                s->crystals.push_back({s->scene, {k, 0.0f, 0.0f}, {0.0f, k, 0.0f}, {0.0f, 0.0f, k}, mid * -k});
                s->at = [shape, look, k, mid, scene = s->scene](Vec3 p) { Matter m{}; m.distance = shape->distance(p * (1.0f / k) + mid) * k; m.look = look.get(); m.local = p; m.specimen = scene.get(); return m; };
                s->quick = [shape, k, mid](Vec3 p) { return shape->distance(p * (1.0f / k) + mid) * k; };
                return SolidPtr(s);
            };
            t.push_back(std::move(m));
        }

        // Combine ------------------------------------------------------------------------------------
        // Move, Join, Around and Collection leave crystals whole: note where each one goes, and what is left without them
        const auto carry_crystals = [&t](std::function<std::vector<CrystalPlace>(const NodeInputs&, const std::vector<SolidPtr>&)> places) {
            t.back().make = [make = t.back().make, places](const NodeInputs& in) -> GraphValue {
                const auto& wires = in.wires.at("in");
                std::vector<SolidPtr> from;
                for (const auto& w : wires) from.push_back(std::get<SolidPtr>(w));
                GraphValue made = make(in);
                if (std::all_of(from.begin(), from.end(), [](const SolidPtr& a) { return a->crystals.empty(); })) return made;
                auto s = std::make_shared<Solid>(*std::get<SolidPtr>(made));
                s->crystals = places(in, from);
                s->whole = std::all_of(from.begin(), from.end(), [](const SolidPtr& a) { return a->whole; });
                s->rest.reset();
                if (s->whole && std::any_of(from.begin(), from.end(), [](const SolidPtr& a) { return a->crystals.empty() || a->rest; })) {
                    NodeInputs others = in;
                    auto& list = others.wires.at("in");
                    for (std::size_t i = 0; i < from.size(); ++i) {
                        if (from[i]->crystals.empty()) continue;
                        if (from[i]->rest) { list[i] = from[i]->rest; continue; }
                        auto nothing = std::make_shared<Solid>();
                        nothing->min = from[i]->min; nothing->max = from[i]->max; nothing->bounded = from[i]->bounded; nothing->detail = from[i]->detail;
                        nothing->at = [](Vec3 p) { Matter m{}; m.local = p; return m; };
                        list[i] = SolidPtr(nothing);
                    }
                    s->rest = std::get<SolidPtr>(make(others));
                }
                return SolidPtr(s);
            };
        };
        const auto put = [](std::vector<CrystalPlace>& out, const Solid& a, const auto& turned, Vec3 by) {
            for (const auto& c : a.crystals) out.push_back({c.scene, turned(c.x), turned(c.y), turned(c.z), turned(c.at) + by});
        };
        t.push_back({"Move", "Combine", "Move, turn and resize", false, {input, color("by", "0,0,0", -5000.0f, 5000.0f, "metres x,y,z"), color("turn", "0,0,0", -360.0f, 360.0f, "degrees about x,y,z"), number("scale", "1", 0.0001f, 10000.0f, "size factor")},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                auto s = like(a);
                const Vec3 by = in.color("by"), an = in.color("turn") * 0.01745329252f;
                const float k = in.num("scale");
                specimen_detail::Bounds b{};
                for (int i = 0; i < 8; ++i) { const Vec3 q = by + control_detail::turn_xyz(Vec3{i & 1 ? a->max.x : a->min.x, i & 2 ? a->max.y : a->min.y, i & 4 ? a->max.z : a->min.z} * k, an); b.add(q, q); }
                s->min = b.lo; s->max = b.hi; s->detail = a->detail * k;
                const bool turned = length3(an) > 0.0f;
                s->at = [=](Vec3 p) { Vec3 q = p - by; if (turned) q = control_detail::unturn_xyz(q, an); Matter m = a->at(q * (1.0f / k)); m.distance *= k; return m; };
                s->quick = [=](Vec3 p) { Vec3 q = p - by; if (turned) q = control_detail::unturn_xyz(q, an); return a->distance(q * (1.0f / k)) * k; };
                return SolidPtr(s);
            }});
        carry_crystals([put](const NodeInputs& in, const std::vector<SolidPtr>& from) {
            std::vector<CrystalPlace> out;
            const Vec3 an = in.color("turn") * 0.01745329252f;
            put(out, *from[0], [&](Vec3 v) { return control_detail::turn_xyz(v * in.num("scale"), an); }, in.color("by"));
            return out;
        });
        t.push_back({"Join", "Combine", "Put solids together; the first wins where they overlap", false, {wire("in", K::SolidWires, "the solids")},
            [](const NodeInputs& in) -> GraphValue {
                std::vector<SolidPtr> all_in;
                for (const auto& w : in.wires.at("in")) all_in.push_back(std::get<SolidPtr>(w));
                auto s = like(all_in[0]);
                for (const auto& a : all_in) {
                    s->min = {std::min(s->min.x, a->min.x), std::min(s->min.y, a->min.y), std::min(s->min.z, a->min.z)};
                    s->max = {std::max(s->max.x, a->max.x), std::max(s->max.y, a->max.y), std::max(s->max.z, a->max.z)};
                    s->detail = std::min(s->detail, a->detail);
                    s->bounded = s->bounded && a->bounded;
                    s->steady = s->steady && a->steady;
                    add_rocks(*s, a->rocks);
                }
                // A solid whose box lies farther away than the nearest one so far cannot win
                const auto near_enough = [](const Solid& a, Vec3 p, float best) { return !a.bounded || box_distance(p, a.min, a.max) < best; };
                s->at = [all_in, near_enough](Vec3 p) {
                    Matter best{};
                    for (std::size_t i = 0; i < all_in.size() && best.distance >= 0.0f; ++i) if (near_enough(*all_in[i], p, best.distance)) { const Matter m = all_in[i]->at(p); if (m.distance < best.distance) best = m; }
                    return best;
                };
                s->quick = [all_in, near_enough](Vec3 p) {
                    float best = Matter{}.distance;
                    for (std::size_t i = 0; i < all_in.size() && best >= 0.0f; ++i) if (near_enough(*all_in[i], p, best)) best = std::min(best, all_in[i]->distance(p));
                    return best;
                };
                return SolidPtr(s);
            }});
        carry_crystals([put](const NodeInputs&, const std::vector<SolidPtr>& from) {
            std::vector<CrystalPlace> out;
            for (const auto& a : from) put(out, *a, [](Vec3 v) { return v; }, {});
            return out;
        });
        t.push_back({"Cut", "Combine", "Take one solid out of another", false, {input, wire("tool", K::SolidWire, "the part to remove")},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in"), b = in.solid("tool");
                auto s = like_with_crystals(a);
                s->steady = a->steady && b->steady;
                s->at = [=](Vec3 p) { Matter m = a->at(p); m.distance = std::max(m.distance, -b->at(p).distance); return m; };
                return SolidPtr(s);
            }});
        t.push_back({"Roughen", "Combine", "Bumps and hollows on the surface", false, {input, number("height", "0.02", 0.0f, 1000.0f, "metres"), number("size", "0.2", 0.0001f, 1000.0f, "metres across"), seed},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                auto s = like_with_crystals(a);
                const float h = in.num("height"), k = 1.0f / in.num("size");
                const std::uint32_t sd = in.seed();
                const Vec3 pad{h, h, h};
                s->min = s->min - pad; s->max = s->max + pad;
                s->at = [=](Vec3 p) { Matter m = a->at(p); if (std::abs(m.distance) < 3.0f * h) m.distance += h * fbm_3d(p * k, 4, sd); return m; };
                return SolidPtr(s);
            }});
        t.push_back({"Break", "Combine", "Crack a solid into blocks; brittle rock gets more and wider gaps", false, {input, number("size", "0.4", 0.001f, 1000.0f, "block size, metres"), number("gap", "0.02", 0.0f, 100.0f, "metres"), seed},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                auto s = like_with_crystals(a);
                const float size = in.num("size"), gap = in.num("gap");
                const std::uint32_t sd = in.seed();
                s->at = [=](Vec3 p) {
                    Matter m = a->at(p);
                    if (m.distance >= 0.0f) return m;
                    const float b = m.rock != nullptr ? m.rock->brittleness : 0.6f;
                    const auto v = voronoi_3d(p * (1.0f / size) + Vec3{1.0f, 1.0f, 1.0f} * (0.12f * fbm_3d(p * (3.0f / size), 2, sd)), 0.95f, sd);
                    m.distance = std::max(m.distance, gap * b - v.edge_distance * size);
                    return m;
                };
                return SolidPtr(s);
            }});
        t.push_back({"Around", "Combine", "Copies in a ring; breaking the symmetry moves, turns and resizes each one", false, {input, number("count", "6", 1.0f, 64.0f, "copies"), number("radius", "0.2", 0.0f, 1000.0f, "metres"), number("breaking", "0", 0.0f, 1.0f, "0 perfect symmetry .. 1 disorder"), seed},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                auto s = like(a);
                const int n = static_cast<int>(in.num("count"));
                const float radius = in.num("radius"), chaos = in.num("breaking");
                const auto copies = around_copies(n, radius, chaos, in.seed());
                const float reach = radius * 1.35f + 1.4f * std::max(length3(a->min), length3(a->max));
                s->min = {-reach, 1.4f * a->min.y - 0.2f * reach * chaos, -reach}; s->max = {reach, 1.4f * a->max.y + 0.2f * reach * chaos, reach};
                s->at = [=](Vec3 p) {
                    Matter best{};
                    for (const auto& c : copies) {
                        const Vec3 q = control_detail::turn(control_detail::turn(p - c.at, {0.0f, 1.0f, 0.0f}, c.angle), normalize3(c.tip + Vec3{1.0e-6f, 0.0f, 0.0f}), length3(c.tip));
                        Matter m = a->at(q * (1.0f / c.scale));
                        m.distance *= c.scale;
                        if (m.distance < best.distance) best = m;
                    }
                    return best;
                };
                return SolidPtr(s);
            }});
        carry_crystals([put](const NodeInputs& in, const std::vector<SolidPtr>& from) {
            std::vector<CrystalPlace> out;
            for (const auto& c : around_copies(static_cast<int>(in.num("count")), in.num("radius"), in.num("breaking"), in.seed()))
                put(out, *from[0], [&](Vec3 v) {
                    return control_detail::turn(control_detail::turn(v * c.scale, normalize3(c.tip + Vec3{1.0e-6f, 0.0f, 0.0f}), -length3(c.tip)), {0.0f, 1.0f, 0.0f}, -c.angle);
                }, c.at);
            return out;
        });
        t.push_back({"Collection", "Combine", "Solids side by side in rows, first at the top left", false, {wire("in", K::SolidWires, "the solids"), number("columns", "4", 1.0f, 64.0f, "how many in a row"), number("spacing", "0.16", 0.001f, 1000.0f, "metres between centres"), number("spacing_y", "0", 0.0f, 1000.0f, "between rows; 0 = the same")},
            [](const NodeInputs& in) -> GraphValue {
                std::vector<SolidPtr> all_in;
                for (const auto& w : in.wires.at("in")) all_in.push_back(std::get<SolidPtr>(w));
                auto s = std::make_shared<Solid>();
                const int cols = std::min(static_cast<int>(in.num("columns")), static_cast<int>(all_in.size())), rows = (static_cast<int>(all_in.size()) + cols - 1) / cols;
                const float gx = in.num("spacing"), gy = in.num("spacing_y") > 0.0f ? in.num("spacing_y") : gx, wx = 0.5f * gx * static_cast<float>(cols), wy = 0.5f * gy * static_cast<float>(rows);
                float back = 0.0f, front = 0.0f, detail = 1.0e6f;
                for (const auto& a : all_in) { if (!a->bounded) throw GraphError("", "the ground has no end; cut a Section first"); back = std::min(back, a->min.z); front = std::max(front, a->max.z); detail = std::min(detail, a->detail); s->steady = s->steady && a->steady; add_rocks(*s, a->rocks); }
                s->min = {-wx, -wy, back}; s->max = {wx, wy, front}; s->bounded = true; s->detail = detail;
                s->at = [=](Vec3 p) {
                    const int c = std::clamp(static_cast<int>(std::floor((p.x + wx) / gx)), 0, cols - 1), r = std::clamp(static_cast<int>(std::floor((wy - p.y) / gy)), 0, rows - 1);
                    const auto i = static_cast<std::size_t>(r * cols + c);
                    if (i >= all_in.size()) return Matter{0.2f * gx, nullptr, nullptr, p};
                    const Solid& a = *all_in[i];
                    const Vec3 mid{0.5f * (a.min.x + a.max.x), 0.5f * (a.min.y + a.max.y), 0.0f}, q{p.x + wx - (static_cast<float>(c) + 0.5f) * gx + mid.x, p.y - wy + (static_cast<float>(r) + 0.5f) * gy + mid.y, p.z};
                    Matter m = a.at(q);
                    const float edge = std::min(0.5f * gx - std::abs(q.x - mid.x), 0.5f * gy - std::abs(q.y - mid.y)); // a neighbour may begin behind the cell's edge
                    if (m.distance > 0.0f) m.distance = std::min(m.distance, std::max(edge, 0.0f) + 0.01f * gx);
                    return m;
                };
                return SolidPtr(s);
            }});
        carry_crystals([put](const NodeInputs& in, const std::vector<SolidPtr>& from) {
            std::vector<CrystalPlace> out;
            const int cols = std::min(static_cast<int>(in.num("columns")), static_cast<int>(from.size())), rows = (static_cast<int>(from.size()) + cols - 1) / cols;
            const float gx = in.num("spacing"), gy = in.num("spacing_y") > 0.0f ? in.num("spacing_y") : gx, wx = 0.5f * gx * static_cast<float>(cols), wy = 0.5f * gy * static_cast<float>(rows);
            for (std::size_t i = 0; i < from.size(); ++i) {
                const Solid& a = *from[i];
                const auto c = static_cast<float>(i % static_cast<std::size_t>(cols)), r = static_cast<float>(i / static_cast<std::size_t>(cols));
                put(out, a, [](Vec3 v) { return v; }, {(c + 0.5f) * gx - wx - 0.5f * (a.min.x + a.max.x), wy - (r + 0.5f) * gy - 0.5f * (a.min.y + a.max.y), 0.0f});
            }
            return out;
        });
        const std::vector<std::string> names{"x", "y", "z", "d", "heat", "grade", "strain"};
        const auto formula = [&](const char* n, const char* d, const char* help) { return SettingInfo{n, K::Formula, d, 0.0f, 0.0f, names, help}; };
        t.push_back({"Formula", "Combine", "Change a solid with your own formulas. x, y, z: place in metres; d: distance to the surface, below 0 inside; heat, grade, strain: 0 to 1", false,
            {input, wire("rock", K::RockWire, "used where 'where' is above 0", true), formula("shape", "d", "new distance to the surface: d-0.01 grows it by 1 cm"), formula("where", "0", "where the second rock shows"), formula("light", "1", "colour multiplier"), formula("rough", "0", "added to the roughness"),
             number("grow", "0", 0.0f, 1000.0f, "metres the shape may reach past the old one")},
            [](const NodeInputs& in) -> GraphValue {
                const SolidPtr a = in.solid("in");
                const RockPtr b = in.rock("rock");
                auto s = like(a);
                if (b) add_rocks(*s, {b});
                const bool same_shape = in.texts.at("shape") == "d", same_light = in.texts.at("light") == "1", same_rough = in.texts.at("rough") == "0";
                const auto shape = in.formulas.at("shape"), where = in.formulas.at("where"), light = in.formulas.at("light"), rough = in.formulas.at("rough");
                const Vec3 pad = Vec3{1.0f, 1.0f, 1.0f} * in.num("grow");
                s->min = s->min - pad; s->max = s->max + pad;
                s->at = [=](Vec3 p) {
                    Matter m = a->at(p);
                    const float v[]{p.x, p.y, p.z, m.distance, m.heat, m.grade, m.strain};
                    if (b && (*where)(v) > 0.0f) { m.rock = b.get(); m.local = p; m.look = nullptr; }
                    if (!same_light) { const float l = (*light)(v); if (std::isfinite(l)) m.light *= std::clamp(l, 0.0f, 100.0f); }
                    if (!same_rough) { const float r = (*rough)(v); if (std::isfinite(r)) m.rough += std::clamp(r, -1.0f, 1.0f); }
                    if (!same_shape) { const float d = (*shape)(v); if (std::isfinite(d)) m.distance = d; }
                    return m;
                };
                if (same_shape) s->quick = [a](Vec3 p) { return a->distance(p); };
                else s->steady = false;
                return SolidPtr(s);
            }});

        // Build: dials and the ends of groups ------------------------------------------------------------
        t.push_back({"Dial", "Build", "A number that many nodes can share: write $name in any number box. Inside a group it becomes a setting of the group", false,
            {number("value", "1", -1.0e6f, 1.0e6f, "the number"), number("low", "0", -1.0e6f, 1.0e6f, "smallest allowed"), number("high", "1", -1.0e6f, 1.0e6f, "largest allowed")},
            [](const NodeInputs&) -> GraphValue { throw GraphError("", "a dial is a number"); }});
        t.push_back({"Input", "Build", "Inside a group: something the group is given. A plain stone stands in while you build", false,
            {{"kind", K::Choice, "solid", 0.0f, 0.0f, {"solid", "rock"}, "what may be connected"}},
            [](const NodeInputs& in) -> GraphValue {
                const RockPtr b = std::make_shared<RockStyle>(rock_style(RockKind::Granite));
                return in.texts.at("kind") == "rock" ? GraphValue(b) : make_node("Block", "rock", b);
            }});
        t.push_back({"Output", "Build", "Inside a group: what the group makes", false, {wire("in", K::SolidWire, "a solid or a rock")},
            [](const NodeInputs&) -> GraphValue { throw GraphError("", "connect something to 'in'"); }});
        return t;
    }();
    return all;
}

[[nodiscard]] inline GraphValue make_node(const char* type, const char* wire, GraphValue value) {
    const NodeType* t = find_node_type(type);
    NodeInputs in{};
    for (const auto& s : t->settings) {
        if (s.kind == SettingKind::Choice) in.texts[s.name] = s.preset;
        else if (s.kind == SettingKind::Number || s.kind == SettingKind::Numbers || s.kind == SettingKind::Color) for (const auto& p : split_list(s.preset)) in.numbers[s.name].push_back(std::strtof(p.c_str(), nullptr));
    }
    in.wires[wire] = {std::move(value)};
    return t->make(in);
}

// Open ground cut to a block, so that it can be shown
[[nodiscard]] inline SolidPtr bounded_solid(const SolidPtr& s) { return s->bounded ? s : std::get<SolidPtr>(make_node("Section", "in", s)); }

// ---- one graph, three kinds of result ------------------------------------------------------------
// Splits every triangle in four, `times` over, and looks the colours up again: rock patterns stay sharp on big flat cuts
inline void refine_colors(PolygonMesh& m, const ProceduralShape& s, int times, unsigned threads = 1U) {
    for (int k = 0; k < times; ++k) {
        std::unordered_map<std::uint64_t, std::uint32_t> middle;
        middle.reserve(m.triangles.size());
        const std::size_t old = m.positions.size();
        std::vector<std::uint32_t> out;
        out.reserve(m.triangles.size() * 4U);
        const auto mid = [&](std::uint32_t a, std::uint32_t b) {
            const std::uint64_t key = (static_cast<std::uint64_t>(std::min(a, b)) << 32U) | std::max(a, b);
            const auto [it, fresh] = middle.try_emplace(key, static_cast<std::uint32_t>(m.positions.size()));
            if (fresh) { m.positions.push_back((m.positions[a] + m.positions[b]) * 0.5f); m.normals.push_back(normalize3(m.normals[a] + m.normals[b])); }
            return it->second;
        };
        for (std::size_t i = 0; i + 2U < m.triangles.size(); i += 3U) {
            const std::uint32_t a = m.triangles[i], b = m.triangles[i + 1U], c = m.triangles[i + 2U], ab = mid(a, b), bc = mid(b, c), ca = mid(c, a);
            out.insert(out.end(), {a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca});
        }
        m.triangles = std::move(out);
        m.looks.resize(m.positions.size());
        const int slices = static_cast<int>((m.positions.size() - old) / 4096U) + 1;
        build_detail::for_slices(slices, threads, [&](int q) {
            for (std::size_t i = old + static_cast<std::size_t>(q) * 4096U; i < std::min(m.positions.size(), old + (static_cast<std::size_t>(q) + 1U) * 4096U); ++i) m.looks[i] = s.look(m.positions[i], m.normals[i]);
        });
    }
}

// A flat colour picture of a slice through the solid, seen from the front: 24-bit sRGB rows from the top, white where empty
[[nodiscard]] inline std::vector<std::uint8_t> solid_picture(const Solid& s, float z, int width, int& height, unsigned threads = 1U) {
    const float step = (s.max.x - s.min.x) / static_cast<float>(width);
    height = std::max(1, static_cast<int>((s.max.y - s.min.y) / step));
    std::vector<std::uint8_t> out(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3U, 255U);
    build_detail::for_slices(height, threads, [&](int y) {
        for (int x = 0; x < width; ++x) {
            const Vec3 p{s.min.x + (static_cast<float>(x) + 0.5f) * step, s.max.y - (static_cast<float>(y) + 0.5f) * step, z};
            const Matter m = s.at(p);
            if (m.distance >= 0.0f) continue;
            const SurfaceLook l = matter_look(m, p, {0.0f, 0.0f, 1.0f}, step);
            std::uint8_t* q = &out[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 3U];
            q[0] = build_detail::to_srgb8(l.color.x);
            q[1] = build_detail::to_srgb8(l.color.y);
            q[2] = build_detail::to_srgb8(l.color.z);
        }
    });
    return out;
}

// A scene for the film and game presets. Minerals keep their full optical materials.
[[nodiscard]] inline SpecimenScene solid_scene(const SolidPtr& s, float cell, int refine, unsigned threads, Vec3 view = {0.30f, 0.26f, 1.0f}) {
    if (s->scene) return *s->scene;
    if (!s->bounded) throw GraphError("", "the ground has no end; cut a Section first");
    // Fit into the size the shaders expect
    const Vec3 mid = (s->min + s->max) * 0.5f, e = s->max - s->min;
    const float k = 2.4f / std::max({e.x, e.y, e.z});
    auto shape = std::make_shared<ProceduralShape>(solid_shape(s, cell));
    auto fitted = std::make_shared<ProceduralShape>();
    fitted->name = shape->name;
    fitted->min = (s->min - mid) * k;
    fitted->max = (s->max - mid) * k;
    fitted->detail_m = cell * k;
    fitted->steady = s->steady;
    fitted->distance = [shape, k, mid](Vec3 p) { return shape->distance(p * (1.0f / k) + mid) * k; };
    fitted->look = [shape, k, mid](Vec3 p, Vec3 n) { return shape->look(p * (1.0f / k) + mid, n); };
    SpecimenScene out{};
    out.name = "node graph";
    SpecimenMaterial m{};
    m.own_colors = true;
    m.roughness = 0.55f;
    m.specular = 0.7f;
    m.diffuse_rough = 0.6f;
    out.materials.push_back(m);
    out.host_mesh = build_polygons(*fitted, cell * k, threads);
    ProceduralShape sharp = *fitted;
    const float part = 1.0f / static_cast<float>(1 << std::max(refine, 0));
    const auto fine = std::make_shared<ProceduralShape>(solid_shape(s, cell * part));
    sharp.look = [fine, k, mid](Vec3 p, Vec3 n) { return fine->look(p * (1.0f / k) + mid, n); };
    if (refine > 0) refine_colors(out.host_mesh, sharp, refine, threads);
    out.shape = fitted;
    out.host_min = fitted->min;
    out.host_max = fitted->max;
    out.host_cell = cell * k;
    out.eye = normalize3(view) * 9.0f;
    out.view_height = 1.9f;
    return out;
}

} // namespace dve::geo
