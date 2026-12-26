// Named presets: ready-made settings for everything that grow_plant() makes, read from .presets files.
#include "bank.hpp"
#include "plant_common.hpp"
#include "veg_line.hpp"

#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>

namespace dve::vegetation {
namespace {
struct Store { std::vector<PlantPreset> list; std::string problem; };
std::mutex guard;                                 // NOLINT
std::vector<std::filesystem::path> extraFolders;  // NOLINT
std::shared_ptr<const Store> kept;                // NOLINT

std::string lower(std::string_view s) { std::string out(s); for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return out; }
std::vector<std::string> words_of(std::string_view s) { std::vector<std::string> out; std::string w; for (const char c : lower(s)) { if (std::isalnum(static_cast<unsigned char>(c)) != 0) w.push_back(c); else if (!w.empty()) { out.push_back(w); w.clear(); } } if (!w.empty()) out.push_back(w); return out; }
std::string trim(std::string_view s) { while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0) s.remove_prefix(1U); while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0) s.remove_suffix(1U); return std::string(s); }
std::string quoted(const std::string& s) { return s.find_first_of(" #") == std::string::npos ? s : '"' + s + '"'; }

void read_file(const std::filesystem::path& path, Store& to) {
    std::ifstream in(path, std::ios::binary); const std::string group = path.stem().string(); std::string row; int number = 0; bool header = false; PlantPreset now;
    const auto wrong = [&](const std::string& why) { if (to.problem.empty()) to.problem = path.filename().string() + " line " + std::to_string(number) + ": " + why; };
    const auto finish = [&] {
        if (now.name.empty()) return;
        if (now.spec.species.empty()) wrong("preset " + now.name + " has no make line");
        else if (std::any_of(to.list.begin(), to.list.end(), [&](const PlantPreset& p) { return p.name == now.name; })) wrong("there are two presets called " + now.name);
        else to.list.push_back(now);
        now = {};
    };
    while (std::getline(in, row)) {
        ++number; const std::string text = trim(row); if (text.empty() || text.front() == '#') continue;
        const auto gap = text.find_first_of(" \t"); const std::string word = text.substr(0, gap), rest = gap == std::string::npos ? std::string{} : trim(std::string_view(text).substr(gap));
        if (!header) { if (text != "DVE_PRESETS 1") { wrong("the first line must be: DVE_PRESETS 1"); return; } header = true; continue; }
        if (word == "preset") {
            finish(); if (rest.empty() || rest.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") != std::string::npos) { wrong("a preset name has small letters, digits and - only: '" + rest + "'"); continue; }
            now.name = rest; now.group = group; continue;
        }
        if (now.name.empty()) { wrong("'" + word + "' stands before the first preset"); continue; }
        if (word == "about") now.about = rest;
        else if (word == "tags") now.tags = words_of(rest);
        else if (word == "make") {
            VegLine line; std::string problem; if (!split_veg_line(text, number, line, problem)) { wrong(problem); continue; }
            now.spec.species = line.name; now.spec.settings = std::move(line.options); if (line.name.starts_with("preset:")) wrong("a preset cannot be made of another preset");
            if (const auto it = now.spec.settings.find("seed"); it != now.spec.settings.end()) { now.spec.seed = static_cast<std::uint32_t>(std::strtoul(it->second.c_str(), nullptr, 10)); now.spec.settings.erase(it); }
            if (const auto it = now.spec.settings.find("height"); it != now.spec.settings.end()) { now.spec.heightMeters = std::strtof(it->second.c_str(), nullptr); now.spec.settings.erase(it); }
        } else if (word == "voxel") { now.voxelMeters = std::strtof(rest.c_str(), nullptr); if (!(now.voxelMeters >= 0.002F && now.voxelMeters <= 1.0F)) wrong("voxel must be a number from 0.002 to 1 (metres)"); }
        else if (word == "field" || word == "light" || word == "ground" || word == "view" || word == "wind" || word == "place" || word == "layer" || word == "plant") now.scene += text + '\n';
        else wrong("'" + word + "' is not known: preset, about, tags, make, voxel, field, light, ground, wind, view, place, layer or plant");
    }
    finish();
}

std::shared_ptr<const Store> load() {
    const std::scoped_lock lock(guard); if (kept) return kept;
    auto store = std::make_shared<Store>(); std::vector<std::filesystem::path> folders; std::error_code none;
    for (const std::filesystem::path& p : {std::filesystem::path("assets/vegetation/presets"), std::filesystem::path("presets/vegetation"),
#ifdef DVE_VEGETATION_PRESETS
                                           std::filesystem::path(DVE_VEGETATION_PRESETS)
#endif
         }) if (std::filesystem::is_directory(p, none)) { folders.push_back(p); break; }
    folders.insert(folders.end(), extraFolders.begin(), extraFolders.end());
    for (const auto& folder : folders) {
        std::vector<std::filesystem::path> files; for (const auto& f : std::filesystem::directory_iterator(folder, none)) if (f.path().extension() == ".presets") files.push_back(f.path());
        std::sort(files.begin(), files.end()); for (const auto& f : files) read_file(f, *store);
    }
    if (store->list.empty() && store->problem.empty()) store->problem = "no presets were found (assets/vegetation/presets)";
    return kept = store;
}

bool has(const std::string& form, std::initializer_list<const char*> of) { return std::any_of(of.begin(), of.end(), [&](const char* f) { return form == f; }); }
} // namespace

void add_preset_folder(const std::filesystem::path& folder) { const std::scoped_lock lock(guard); extraFolders.push_back(folder); kept.reset(); }

std::vector<PlantPreset> plant_presets(std::string* problem) { const auto store = load(); set_error(problem, store->problem); return store->list; }

std::vector<PlantPreset> find_presets(std::string_view text) {
    const auto store = load(); const auto asked = words_of(text); if (asked.empty()) return store->list;
    std::vector<std::pair<int, const PlantPreset*>> all, some;
    for (const PlantPreset& p : store->list) {
        const auto name = words_of(p.name), about = words_of(p.about); int score = 0; std::size_t met = 0;
        for (const std::string& w : asked) {
            const auto in = [&](const std::vector<std::string>& list) { int best = 0; for (const auto& have : list) best = std::max(best, have == w ? 3 : have.starts_with(w) || (w.size() > 3U && w.starts_with(have) && have.size() > 3U) ? 2 : 0); return best; };
            const int s = 4 * in(name) + 3 * in(p.tags) + (p.group.starts_with(w) || w.starts_with(p.group) ? 6 : 0) + in(about) + (lower(p.spec.species).find(w) != std::string::npos ? 3 : 0); score += s; met += s > 0 ? 1U : 0U;
        }
        if (met == asked.size()) all.emplace_back(score, &p); else if (met > 0U) some.emplace_back(score, &p);
    }
    auto& best = all.empty() ? some : all; std::stable_sort(best.begin(), best.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<PlantPreset> out; for (const auto& [score, p] : best) out.push_back(*p); return out;
}

std::optional<PlantPreset> plant_preset(std::string_view name, std::string* error) {
    if (name.starts_with("preset:")) name.remove_prefix(7U);
    const auto store = load(); for (const PlantPreset& p : store->list) if (p.name == name) return p;
    std::string near; int n = 0; for (const PlantPreset& p : find_presets(name)) if (n++ < 8) near += (near.empty() ? "" : ", ") + p.name;
    set_error(error, !store->problem.empty() && store->list.empty() ? store->problem : "no preset is called '" + std::string(name) + "'" + (near.empty() ? "" : "; near it: " + near)); return std::nullopt;
}

std::string preset_line(const PlantPreset& p) { std::string s = quoted(p.spec.species); if (p.spec.seed != 1U) s += " seed=" + std::to_string(p.spec.seed); if (p.spec.heightMeters > 0.0F) { std::ostringstream h; h << " height=" << p.spec.heightMeters; s += h.str(); } for (const auto& [k, v] : p.spec.settings) s += ' ' + k + '=' + quoted(v); return s; }

std::string preset_scene(const PlantPreset& p, float voxels, bool film, const PlantSpec* overrides) {
    const std::string form = p.spec.species.find(':') == std::string::npos ? "tree" : p.spec.species.substr(0U, p.spec.species.find(':'));
    const bool piece = has(form, {"crystal", "gem", "metal", "ore", "specimen"}), small = piece || form == "soil" || has(form, {"stone", "fungus", "moss", "lichen", "twig", "leaf", "litter"}), rock = has(form, {"cliff", "cave", "quarry"}), tree = form == "tree", soil = form == "soil", bank = form == "bank";
    const auto setting = [&](const char* key) -> const std::string* { if (overrides) if (const auto it = overrides->settings.find(key); it != overrides->settings.end()) return &it->second; const auto it = p.spec.settings.find(key); return it == p.spec.settings.end() ? nullptr : &it->second; };
    float square = 2.4F; if (const std::string* size = setting("size"); soil && size) { try { square = std::stof(*size); } catch (...) {} }
    float tall = 0.0F; if (bank) { try { if (const std::string* t = setting("tall")) tall = std::stof(*t); } catch (...) {} } if (p.spec.heightMeters > 0.0F) tall = p.spec.heightMeters; if (overrides && overrides->heightMeters > 0.0F) tall = overrides->heightMeters; if (tall <= 0.0F) tall = bank_height(p.spec.species.substr(std::min<std::size_t>(5U, p.spec.species.size())));
    const auto given = [&](const char* word) { return p.scene.starts_with(std::string(word) + ' ') || p.scene.find('\n' + std::string(word) + ' ') != std::string::npos; };
    std::ostringstream s; s << "DVE_VEGETATION 1\n# " << p.name << ": " << p.about << '\n';
    if (!given("field")) s << "field size=" << (tree ? 120 : rock ? 60 : 40) << " spacing=" << (tree || rock ? 1.0F : 0.25F) << " seed=1 quality=" << (film ? "film" : "game") << '\n';
    if (!given("wind")) s << "wind speed=" << (rock || small ? 0 : 1) << '\n';
    if (!given("light")) s << (form == "gem" ? "light sky=jewel exposure=1.3\n" : piece ? "light sky=studio exposure=1.3\n" : soil ? "light sky=physical azimuth=300 height=40 exposure=1.3\n" : bank ? "light sky=physical azimuth=212 height=52 exposure=1.3 sun=0.7\n" : form == "root" ? "light sky=physical azimuth=215 height=48 exposure=1.2 sun=0.8\n" : "light sky=physical azimuth=215 height=42 exposure=0.5\n");
    if (!given("ground") && piece) s << "ground none\n";
    else if (!given("ground")) s << "ground soil=" << (small || form == "stump" || bank || form == "root" || form == "log" ? "dirt" : rock ? "gravel" : tree || form == "turf" ? "loam" : "dirt") << " hills=0 bumps=" << (small || bank || form == "root" ? 0.0F : 0.05F) << " tile=" << (small ? 1.5F : 3.0F) << " shade=0.4" << (form == "turf" || tree ? " cover=0.6" : "") << '\n';
    s << p.scene << "place preset:" << p.name << " x=0 z=0" << (soil || bank ? " repeat=3" : "");
    if (overrides) { if (overrides->seed != 1U) s << " seed=" << overrides->seed; if (overrides->heightMeters > 0.0F) s << " height=" << overrides->heightMeters; for (const auto& [k, v] : overrides->settings) s << ' ' << k << '=' << quoted(v); }
    if (voxels > 0.0F) s << " voxels=" << voxels; s << '\n';
    if (!given("view") && soil) s << "view main x=0 z=" << 0.45F * square << " eye=" << 0.55F * square << " to_x=0 to_z=0 to_eye=0 fov=46\n";
    else if (!given("view") && bank) s << "view main x=0 z=" << 0.5F + 1.65F * tall << " eye=" << 0.25F + 1.05F * tall << " to_x=0 to_z=0 to_eye=" << 0.62F * tall << " fov=42\n";
    else if (!given("view")) s << "view main fit=" << (piece ? 1.1F : rock ? 1.25F : 0.95F) << " from=" << (piece ? 0 : rock ? 8 : 18) << " above=" << (form == "gem" ? 42 : piece ? 6 : form == "moss" || form == "litter" ? 28 : small ? 20 : rock ? 5 : tree ? 3 : 10) << " fov=" << (rock ? 50 : 32) << '\n';
    return s.str();
}
} // namespace dve::vegetation
