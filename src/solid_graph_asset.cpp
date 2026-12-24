#include "dve/solid_graph_asset.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <map>
#include <stdexcept>
#include <thread>
#include <tuple>

#include "dve/crystal_finder.hpp"
#include "dve/game_save.hpp"
#include "dve/geology/solid_graph.hpp"

namespace dve {
namespace {

// Raise this when the same graph text gives different voxels or polygons than before.
constexpr std::uint64_t kSolidGraphRevision = 2U;
constexpr std::size_t kMaximumPaletteColors = 255U; // material 0 is air

[[nodiscard]] std::string number_text(float value) {
    std::array<char, 48> buffer{};
    const auto r = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    return {buffer.data(), r.ptr};
}

[[nodiscard]] bool good_name(std::string_view s) { return geo::SolidGraph::good_name(s); }

// ---- physical rock properties ------------------------------------------------------------------

[[nodiscard]] float rock_density(geo::RockKind kind) noexcept {
    using R = geo::RockKind;
    switch (kind) {
    case R::Conglomerate: return 2500.0F;
    case R::RedSandstone:
    case R::BuffSandstone: return 2350.0F;
    case R::Siltstone: return 2550.0F;
    case R::Shale: return 2450.0F;
    case R::Limestone: return 2600.0F;
    case R::Coal: return 1400.0F;
    case R::Granite: return 2670.0F;
    case R::Pegmatite: return 2620.0F;
    case R::Gabbro: return 3000.0F;
    case R::Basalt: return 2950.0F;
    case R::Andesite: return 2650.0F;
    case R::Slate: return 2750.0F;
    case R::Schist: return 2800.0F;
    case R::Gneiss: return 2720.0F;
    case R::Marble: return 2700.0F;
    case R::Quartzite: return 2650.0F;
    case R::Hornfels: return 2800.0F;
    case R::FaultBreccia: return 2400.0F;
    case R::VeinQuartz: return 2650.0F;
    case R::Alluvium: return 1900.0F;
    case R::Wood: return 650.0F;
    }
    return 2650.0F;
}

// Tags carried by every voxel and vertex: 0 = a mineral, kClearTag = one that light passes through, else rock
// number + 1 in the low byte and, in the high byte, the kind it became through heat and pressure.
constexpr std::uint16_t kClearTag = 0x0100U;
[[nodiscard]] std::uint16_t rock_tag(std::size_t index, geo::RockKind kind) noexcept {
    return static_cast<std::uint16_t>((std::min<std::size_t>(index, 254U) + 1U) | static_cast<std::size_t>(kind) << 8U);
}

struct Physical {
    std::string name{"Mineral"};
    float density{2700.0F}, strength{1.0F}, fracture{1.0F};
};

[[nodiscard]] Physical physical_for(std::uint16_t tag, const std::vector<geo::RockPtr>& rocks) {
    Physical out;
    if ((tag & 0xFFU) == 0U) return out;
    const auto kind = static_cast<geo::RockKind>(tag >> 8U);
    const geo::RockInfo& info = geo::rock_info(kind);
    float hardness = info.hardness, brittleness = info.brittleness, tensile = info.tensile_mpa;
    const std::size_t index = (tag & 0xFFU) - 1U;
    if (index < rocks.size() && rocks[index]->kind == kind) { // unchanged rock keeps its own dials
        hardness = rocks[index]->hardness;
        brittleness = rocks[index]->brittleness;
        tensile = rocks[index]->tensile_mpa * (0.5F + 0.5F * rocks[index]->ductile_strength) /
                  (0.5F + 0.5F * info.ductile_strength);
    }
    out.name = info.title;
    out.density = rock_density(kind);
    // 1 is an everyday stone: 8 MPa in tension, hardness 6, brittleness 0.7
    out.strength = std::clamp(tensile / 8.0F, 0.05F, 8.0F);
    out.fracture = std::clamp(hardness / 6.0F * (1.7F - brittleness), 0.05F, 8.0F);
    return out;
}

void apply_physical(VoxelMaterialDefinition& m, const Physical& p) {
    m.densityKilogramsPerCubicMeter = p.density;
    m.structuralStrength = p.strength;
    m.fractureResistance = p.fracture;
}

// ---- shape in object space ---------------------------------------------------------------------

struct Prepared {
    geo::SolidPtr solid;
    geo::ProceduralShape shape; // in graph metres, tagged with its rocks
    float cell{};               // in graph metres
};

[[nodiscard]] geo::SurfaceLook tagged_look(const geo::Solid& s, geo::Vec3 p, geo::Vec3 n, float cell) {
    const geo::Matter m = s.at(p - n * (0.35F * cell));
    geo::SurfaceLook look = geo::matter_look(m, p, n, 0.5F * cell);
    if (m.look == nullptr && m.rock != nullptr) {
        const auto it = std::find_if(s.rocks.begin(), s.rocks.end(), [&](const geo::RockPtr& r) { return r.get() == m.rock; });
        look.tag = rock_tag(static_cast<std::size_t>(it - s.rocks.begin()), geo::metamorphosed(m.rock->kind, m.heat, m.grade));
    } else {
        look.tag = !s.crystals.empty() && m.specimen != nullptr && look.tag > 0U && look.tag <= m.specimen->materials.size() &&
                           m.specimen->materials[look.tag - 1U].kind == geo::OpticKind::Clear ? kClearTag : std::uint16_t{0U};
    }
    return look;
}

[[nodiscard]] double grid_cells(geo::Vec3 e, float cell) noexcept {
    return (static_cast<double>(e.x) / cell + 3.0) * (static_cast<double>(e.y) / cell + 3.0) * (static_cast<double>(e.z) / cell + 3.0);
}
// A cell size at which the box `e` stays within `most` cells
[[nodiscard]] float fitting_cell(geo::Vec3 e, float cell, std::uint64_t most) noexcept {
    return static_cast<float>(cell * std::cbrt(grid_cells(e, cell) / static_cast<double>(most)) * 1.05);
}

[[nodiscard]] Prepared prepare(std::string_view text, const SolidGraphUse& use, std::uint64_t mostCells) {
    if (const std::string wrong = solid_graph_use_error(use); !wrong.empty()) throw std::runtime_error(wrong);
    if (text.size() > kMaximumSolidGraphTextBytes) throw std::runtime_error("the graph file is larger than 4 MiB");
    geo::SolidGraph graph = geo::SolidGraph::parse(std::string(text));
    if (graph.nodes.empty()) throw std::runtime_error("the graph has no nodes");
    for (const auto& [name, value] : use.dials) {
        const geo::GraphNode* n = graph.find(name);
        if (n == nullptr || n->type != "Dial") throw std::runtime_error("there is no dial called '" + name + "'");
        graph.set(name, "value", number_text(value));
    }
    geo::SolidEvaluator run;
    Prepared out;
    // Open ground is cut to a block and a lone rock becomes a hand sample, as in the editor
    out.solid = geo::bounded_solid(run.solid(graph, use.node.empty() ? graph.nodes.back().name : use.node));
    out.cell = (use.cellMeters > 0.0F ? use.cellMeters : out.solid->detail * use.scale) / use.scale;
    if (!(out.cell > 0.0F) || !std::isfinite(out.cell)) throw std::runtime_error("the cell size is not usable");
    const geo::Vec3 size = out.solid->max - out.solid->min;
    if (use.cellMeters == 0.0F && grid_cells(size, out.cell) > static_cast<double>(mostCells)) out.cell = fitting_cell(size, out.cell, mostCells);
    out.shape = geo::solid_shape(out.solid, out.cell);
    out.shape.look = [s = out.solid, cell = out.cell](geo::Vec3 p, geo::Vec3 n) { return tagged_look(*s, p, n, cell); };
    return out;
}

void check_size(const Prepared& p, const SolidGraphUse& use, std::uint64_t most) {
    const geo::Vec3 e = p.shape.max - p.shape.min;
    const double cells = grid_cells(e, p.cell);
    if (!std::isfinite(cells) || cells <= 0.0) throw std::runtime_error("the solid has no usable size");
    if (cells > static_cast<double>(most)) {
        throw std::runtime_error("cell size " + number_text(p.cell * use.scale) + " m is too fine for this solid; use " +
                                 number_text(fitting_cell(e, p.cell, most) * use.scale) + " m or more");
    }
}

// ---- crystals ----------------------------------------------------------------------------------

[[nodiscard]] Float3 metres(geo::Vec3 v, const SolidGraphUse& use) noexcept { return {v.x * use.scale, v.y * use.scale, v.z * use.scale}; }

[[nodiscard]] std::vector<CrystalPlacement> crystal_placements(const Prepared& p, const SolidGraphUse& use) {
    std::vector<CrystalPlacement> out;
    for (const geo::CrystalPlace& c : p.solid->crystals) out.push_back({c.scene, metres(c.x, use), metres(c.y, use), metres(c.z, use), metres(c.at, use)});
    return out;
}

// ---- voxels ------------------------------------------------------------------------------------

struct Swatch { // voxels that look nearly the same
    std::array<double, 4> sum{};
    std::uint64_t count{};
    std::uint16_t tag{};
    bool metal{};
    std::size_t entry{};
    [[nodiscard]] double mean(std::size_t channel) const { return sum[channel] / static_cast<double>(count); }
};
using SwatchKey = std::tuple<std::uint16_t, std::uint8_t, std::uint8_t, std::uint8_t, std::uint8_t, std::uint8_t>;

[[nodiscard]] SwatchKey swatch_key(const geo::Voxel& v) {
    return {v.tag, static_cast<std::uint8_t>(v.metallic >= 128U), static_cast<std::uint8_t>(v.r >> 2U),
            static_cast<std::uint8_t>(v.g >> 2U), static_cast<std::uint8_t>(v.b >> 2U), static_cast<std::uint8_t>(v.roughness >> 4U)};
}

[[nodiscard]] float srgb_to_linear(double v) {
    const auto s = static_cast<float>(v / 255.0);
    return s <= 0.04045F ? s / 12.92F : std::pow((s + 0.055F) / 1.055F, 2.4F);
}

// Splits the swatches into at most 255 groups: never across rocks, and otherwise where colours differ most.
[[nodiscard]] std::vector<std::vector<Swatch*>> group_swatches(std::map<SwatchKey, Swatch>& swatches) {
    std::map<std::pair<std::uint16_t, bool>, std::vector<Swatch*>> byRock;
    for (auto& [key, s] : swatches) byRock[{s.tag, s.metal}].push_back(&s);
    if (byRock.size() > kMaximumPaletteColors) throw std::runtime_error("the solid has more than 255 kinds of rock");
    struct Box { std::vector<Swatch*> items; std::size_t axis{}; double score{}; };
    const auto measure = [](std::vector<Swatch*> items) {
        Box b{std::move(items), 0U, 0.0};
        double weight = 0.0;
        for (const Swatch* s : b.items) weight += static_cast<double>(s->count);
        for (std::size_t c = 0; c < 4U; ++c) {
            double mean = 0.0, spread = 0.0;
            for (const Swatch* s : b.items) mean += s->mean(c) * static_cast<double>(s->count) / weight;
            for (const Swatch* s : b.items) spread += (s->mean(c) - mean) * (s->mean(c) - mean) * static_cast<double>(s->count);
            if (c == 3U) spread *= 0.25; // roughness is harder to see than colour
            if (spread > b.score && b.items.size() > 1U) { b.score = spread; b.axis = c; }
        }
        return b;
    };
    std::vector<Box> boxes;
    for (auto& [rock, items] : byRock) boxes.push_back(measure(std::move(items)));
    while (boxes.size() < kMaximumPaletteColors) {
        const auto widest = std::max_element(boxes.begin(), boxes.end(), [](const Box& a, const Box& b) { return a.score < b.score; });
        if (widest->score <= 0.0) break;
        std::vector<Swatch*> items = std::move(widest->items);
        const std::size_t axis = widest->axis;
        std::stable_sort(items.begin(), items.end(), [&](const Swatch* a, const Swatch* b) { return a->mean(axis) < b->mean(axis); });
        double total = 0.0, weight = 0.0;
        for (const Swatch* s : items) { total += s->mean(axis) * static_cast<double>(s->count); weight += static_cast<double>(s->count); }
        auto cut = std::find_if(items.begin(), items.end(), [&](const Swatch* s) { return s->mean(axis) > total / weight; });
        if (cut == items.begin() || cut == items.end()) cut = items.begin() + static_cast<std::ptrdiff_t>(items.size() / 2U);
        std::vector<Swatch*> upper(cut, items.end());
        items.erase(cut, items.end());
        *widest = measure(std::move(items));
        boxes.push_back(measure(std::move(upper)));
    }
    std::vector<std::vector<Swatch*>> out;
    for (Box& b : boxes) out.push_back(std::move(b.items));
    return out;
}

[[nodiscard]] CookedVoxelAsset cook_voxels(Prepared p, const SolidGraphUse& use, std::uint64_t objectId, unsigned threads) {
    // Line the grid up with the object's origin, so voxels and polygons of one graph lie on each other
    const auto first = [&](float v) { return static_cast<std::int32_t>(std::floor(v / p.cell + 1.0e-4F)); };
    const Int3 offset{first(p.shape.min.x), first(p.shape.min.y), first(p.shape.min.z)};
    p.shape.min = geo::Vec3{static_cast<float>(offset.x), static_cast<float>(offset.y), static_cast<float>(offset.z)} * p.cell;
    check_size(p, use, kMaximumSolidGraphVoxelCells);
    const geo::VoxelGrid grid = geo::build_voxels(p.shape, p.cell, threads);

    std::map<SwatchKey, Swatch> swatches;
    for (const geo::Voxel& v : grid.voxels) {
        if (v.solid == 0U) continue;
        Swatch& s = swatches[swatch_key(v)];
        s.tag = v.tag;
        s.metal = v.metallic >= 128U;
        ++s.count;
        const std::array<std::uint8_t, 4> c{v.r, v.g, v.b, v.roughness};
        for (std::size_t i = 0; i < 4U; ++i) s.sum[i] += static_cast<double>(c[i]);
    }
    std::vector<std::uint8_t> clear{0U};
    if (swatches.empty()) throw std::runtime_error("no voxel is inside the solid; use a smaller cell size");

    CookedVoxelAsset asset(objectId);
    asset.voxelSizeMeters = p.cell * use.scale;
    asset.materials.emplace_back();
    asset.materials.back().name = "Air";
    std::map<std::string, int> numbered;
    for (const auto& group : group_swatches(swatches)) {
        std::array<double, 4> mean{};
        double weight = 0.0;
        for (Swatch* s : group) {
            s->entry = asset.materials.size();
            for (std::size_t i = 0; i < 4U; ++i) mean[i] += s->sum[i];
            weight += static_cast<double>(s->count);
        }
        for (double& c : mean) c /= weight;
        const Physical physical = physical_for(group.front()->tag, p.solid->rocks);
        VoxelMaterialDefinition m;
        m.name = physical.name + " " + std::to_string(++numbered[physical.name]);
        m.baseColor = {srgb_to_linear(mean[0]), srgb_to_linear(mean[1]), srgb_to_linear(mean[2]), 1.0F};
        m.roughness = std::clamp(static_cast<float>(mean[3] / 255.0), 0.03F, 1.0F);
        m.metallic = group.front()->metal ? 1.0F : 0.0F;
        apply_physical(m, physical);
        clear.push_back(group.front()->tag == kClearTag ? 1U : 0U);
        asset.materials.push_back(std::move(m));
    }
    if (std::find(clear.begin(), clear.end(), std::uint8_t{1U}) != clear.end())
        asset.crystals = std::make_shared<const CrystalOptics>(CrystalOptics{crystal_placements(p, use), std::move(clear), {}});

    constexpr int edge = static_cast<int>(kBrickDim);
    const BrickKey low = brick_key_from_voxel(offset);
    const BrickKey high = brick_key_from_voxel({offset.x + grid.nx - 1, offset.y + grid.ny - 1, offset.z + grid.nz - 1});
    for (std::int32_t bz = low.z; bz <= high.z; ++bz)
        for (std::int32_t by = low.y; by <= high.y; ++by)
            for (std::int32_t bx = low.x; bx <= high.x; ++bx) {
                VoxelBrickSnapshot brick{{bx, by, bz}, 1U, {}, 0U};
                bool used = false;
                for (int z = 0; z < edge; ++z)
                    for (int y = 0; y < edge; ++y)
                        for (int x = 0; x < edge; ++x) {
                            const int gx = bx * edge + x - offset.x, gy = by * edge + y - offset.y, gz = bz * edge + z - offset.z;
                            if (!grid.solid(gx, gy, gz)) continue;
                            const geo::Voxel& v = grid.voxels[grid.index(gx, gy, gz)];
                            brick.materials[voxel_index_unchecked({x, y, z})] = static_cast<MaterialId>(swatches.at(swatch_key(v)).entry);
                            used = true;
                        }
                if (!used) continue;
                brick.contentHash = VoxelObject::brick_content_hash(brick.materials);
                std::string error;
                if (!asset.object.replace_brick(brick, &error)) throw std::runtime_error("could not store voxels: " + error);
            }
    return asset;
}

// ---- polygons ----------------------------------------------------------------------------------

[[nodiscard]] VoxelMaterialDefinition mineral_material(const geo::SpecimenMaterial& s) {
    VoxelMaterialDefinition m;
    m.name = s.name.empty() ? "Mineral" : s.name;
    m.metallic = s.kind == geo::OpticKind::Metal || s.kind == geo::OpticKind::MetalPlate ? 1.0F : 0.0F;
    m.roughness = std::clamp(s.roughness, 0.03F, 1.0F);
    m.indexOfRefraction = std::clamp(s.ior, 1.0F, 3.0F);
    if (s.kind == geo::OpticKind::Clear) { // drawn with its body colour under a polished face
        m.clearCoat = 1.0F;
        m.clearCoatRoughness = m.roughness;
        m.roughness = std::max(m.roughness, 0.25F);
    }
    if (s.film_nm > 0.0F) {
        m.iridescence = 1.0F;
        m.iridescenceIor = std::clamp(s.film_ior, 1.0F, 3.0F);
        m.iridescenceThicknessNm = s.film_nm;
    }
    m.emissive = {std::max(s.emission.x, 0.0F), std::max(s.emission.y, 0.0F), std::max(s.emission.z, 0.0F)};
    apply_physical(m, Physical{});
    return m;
}

void append(geo::PolygonMesh& to, const geo::PolygonMesh& from) {
    const auto first = static_cast<std::uint32_t>(to.positions.size());
    to.positions.insert(to.positions.end(), from.positions.begin(), from.positions.end());
    to.normals.insert(to.normals.end(), from.normals.begin(), from.normals.end());
    to.looks.insert(to.looks.end(), from.looks.begin(), from.looks.end());
    for (const std::uint32_t i : from.triangles) to.triangles.push_back(first + i);
}

// Triangles of a solid with, for each vertex, where its surface comes from
struct Surface {
    geo::PolygonMesh mesh;
    std::vector<std::uint32_t> source;  // per vertex: 0 = rock or a blend of many things, else the number of a specimen + 1
    std::vector<std::uint32_t> crystal; // per vertex: CrystalOptics id of a clear crystal, or kNone
    std::vector<const geo::SpecimenScene*> scenes;
};

// Specimens that nothing has changed keep the exact flat faces of their crystals. Tags are material + 1.
void add_crystal_faces(Surface& out, const Prepared& p, const SolidGraphUse& use, unsigned threads) {
    for (std::size_t place = 0; place < p.solid->crystals.size(); ++place) {
        const geo::CrystalPlace& at = p.solid->crystals[place];
        const geo::SpecimenScene& scene = *at.scene;
        std::vector<std::uint32_t> crystalOf;
        const geo::PolygonMesh all = geo::specimen_facet_mesh(scene, &crystalOf);
        auto known = std::find(out.scenes.begin(), out.scenes.end(), &scene);
        if (known == out.scenes.end()) known = out.scenes.insert(out.scenes.end(), &scene);
        const auto source = static_cast<std::uint32_t>(known - out.scenes.begin()) + 1U;
        const float k = 1.0F / geo::length3(at.x);
        const auto put = [&](geo::Vec3 v) { return at.x * v.x + at.y * v.y + at.z * v.z; };

        // Crystals are split off one by one, so that refining colours never joins two of them
        std::map<std::pair<std::uint16_t, std::uint32_t>, geo::PolygonMesh> parts;
        std::vector<std::uint32_t> moved(all.positions.size(), CrystalOptics::kNone);
        for (std::size_t i = 0; i + 2U < all.triangles.size(); i += 3U) {
            const std::uint32_t head = all.triangles[i];
            const std::uint16_t tag = all.looks[head].tag;
            const bool clear = crystalOf[head] != CrystalOptics::kNone && scene.materials.at(tag - 1U).kind == geo::OpticKind::Clear;
            geo::PolygonMesh& part = parts[{tag, clear ? crystalOf[head] : CrystalOptics::kNone}];
            for (std::size_t c = 0; c < 3U; ++c) {
                const std::uint32_t old = all.triangles[i + c];
                if (moved[old] == CrystalOptics::kNone || all.looks[old].tag != tag) {
                    moved[old] = static_cast<std::uint32_t>(part.positions.size());
                    part.positions.push_back(put(all.positions[old]) + at.at);
                    part.normals.push_back(put(all.normals[old]) * k);
                    part.looks.push_back(all.looks[old]);
                }
                part.triangles.push_back(moved[old]);
            }
        }
        for (auto& [key, part] : parts) {
            geo::refine_colors(part, p.shape, static_cast<int>(use.colorDetail), threads);
            for (geo::SurfaceLook& look : part.looks) look.tag = key.first;
            append(out.mesh, part);
            out.source.resize(out.mesh.positions.size(), source);
            out.crystal.resize(out.mesh.positions.size(), key.second == CrystalOptics::kNone ? CrystalOptics::kNone
                : static_cast<std::uint32_t>(place) << CrystalOptics::kCrystalBits | key.second);
        }
    }
}

// Everything else is a surface through a grid of cells
void add_grid_surface(Surface& out, const Prepared& p, const geo::SolidPtr& solid, const SolidGraphUse& use, unsigned threads) {
    geo::ProceduralShape shape = p.shape;
    if (solid != p.solid) {
        shape.distance = [solid](geo::Vec3 q) { return solid->distance(q); };
        shape.steady = solid->steady;
        shape.look = [solid, cell = p.cell](geo::Vec3 q, geo::Vec3 n) { return tagged_look(*solid, q, n, cell); };
    }
    geo::PolygonMesh mesh = geo::build_polygons(shape, p.cell, threads);
    if (use.colorDetail > 0U) {
        if (mesh.triangles.size() * (1ULL << (2U * use.colorDetail)) > 48ULL * 1024ULL * 1024ULL)
            throw std::runtime_error("colorDetail " + std::to_string(use.colorDetail) + " gives too many triangles; use a lower value");
        const float part = p.cell / static_cast<float>(1U << use.colorDetail);
        shape.look = [solid, part](geo::Vec3 q, geo::Vec3 n) { return tagged_look(*solid, q, n, part); };
        geo::refine_colors(mesh, shape, static_cast<int>(use.colorDetail), threads);
    }
    append(out.mesh, mesh);
    out.source.resize(out.mesh.positions.size(), 0U);
    if (!solid->crystals.empty()) {
        const CrystalFinder finder(crystal_placements(p, use));
        for (std::size_t i = out.crystal.size(); i < out.mesh.positions.size(); ++i)
            out.crystal.push_back(out.mesh.looks[i].tag == kClearTag ? finder.at(metres(out.mesh.positions[i], use)) : CrystalOptics::kNone);
    }
    out.crystal.resize(out.mesh.positions.size(), CrystalOptics::kNone);
}

[[nodiscard]] CookedPolygonAsset cook_polygons(const Prepared& p, const SolidGraphUse& use, std::uint64_t objectId, unsigned threads) {
    // Whole specimens keep their exact faces; more than this many kinds of them share one surface instead
    std::vector<const geo::SpecimenScene*> scenes;
    for (const geo::CrystalPlace& c : p.solid->crystals)
        if (std::find(scenes.begin(), scenes.end(), c.scene.get()) == scenes.end()) scenes.push_back(c.scene.get());
    std::size_t minerals = 0U;
    for (const geo::SpecimenScene* scene : scenes) minerals += scene->materials.size();
    const bool exact = !p.solid->crystals.empty() && p.solid->whole && minerals <= 160U;
    const geo::SolidPtr others = exact ? p.solid->rest : p.solid;
    if (others) check_size(p, use, kMaximumSolidGraphPolygonCells);
    Surface surface;
    if (exact) add_crystal_faces(surface, p, use, threads);
    if (others) add_grid_surface(surface, p, others, use, threads);
    const geo::PolygonMesh& mesh = surface.mesh;
    if (mesh.triangles.empty()) throw std::runtime_error("the solid has no surface at this cell size; use a smaller one");

    CookedPolygonAsset asset;
    asset.objectId = objectId;
    asset.vertices.reserve(mesh.positions.size());
    asset.bounds = {{1.0e30F, 1.0e30F, 1.0e30F}, {-1.0e30F, -1.0e30F, -1.0e30F}};
    for (std::size_t i = 0; i < mesh.positions.size(); ++i) {
        const geo::Vec3 q = mesh.positions[i] * use.scale, n = mesh.normals[i];
        const geo::SurfaceLook& look = mesh.looks[i];
        const geo::CrystalFrame f = geo::crystal_frame(n);
        PolygonVertex v;
        v.position = {q.x, q.y, q.z};
        v.normal = {n.x, n.y, n.z};
        v.tangent = {f.u.x, f.u.y, f.u.z, 1.0F};
        v.texcoord = {q.x, q.y};
        v.color = {std::clamp(look.color.x, 0.0F, 1.0F), std::clamp(look.color.y, 0.0F, 1.0F), std::clamp(look.color.z, 0.0F, 1.0F), 1.0F};
        asset.vertices.push_back(v);
        asset.bounds.minimum = {std::min(asset.bounds.minimum.x, q.x), std::min(asset.bounds.minimum.y, q.y), std::min(asset.bounds.minimum.z, q.z)};
        asset.bounds.maximum = {std::max(asset.bounds.maximum.x, q.x), std::max(asset.bounds.maximum.y, q.y), std::max(asset.bounds.maximum.z, q.z)};
    }

    // Colours live on the vertices. Triangles are grouped by rock or mineral, metal and eight steps of roughness.
    // Specimens keep the materials of their minerals. Clear crystals are always apart from everything else.
    using Group = std::tuple<std::uint32_t, std::uint16_t, bool, std::uint32_t>;
    std::map<Group, std::vector<std::uint32_t>> groups;
    const auto sort_into = [&](bool byRoughness) {
        groups.clear();
        for (std::size_t i = 0; i + 2U < mesh.triangles.size(); i += 3U) {
            const std::array<std::uint32_t, 3> t{mesh.triangles[i], mesh.triangles[i + 1U], mesh.triangles[i + 2U]};
            const float rough = (mesh.looks[t[0]].roughness + mesh.looks[t[1]].roughness + mesh.looks[t[2]].roughness) / 3.0F;
            const float metal = (mesh.looks[t[0]].metallic + mesh.looks[t[1]].metallic + mesh.looks[t[2]].metallic) / 3.0F;
            const std::uint32_t source = surface.source[t[0]];
            const auto step = byRoughness && source == 0U ? static_cast<std::uint32_t>(std::clamp(rough, 0.0F, 0.999F) * 8.0F) : 5U;
            auto& list = groups[Group{source, mesh.looks[t[0]].tag, source == 0U && metal >= 0.5F, step}];
            list.insert(list.end(), t.begin(), t.end());
        }
    };
    sort_into(true);
    if (groups.size() > 256U) sort_into(false);
    if (groups.size() > 256U) throw std::runtime_error("the solid has more than 256 kinds of surface");
    asset.indices.reserve(mesh.triangles.size());
    std::vector<std::uint8_t> clear;
    for (const auto& [key, list] : groups) {
        const auto& [source, tag, metal, step] = key;
        VoxelMaterialDefinition m;
        bool seeThrough = tag == kClearTag;
        if (source > 0U) {
            const geo::SpecimenMaterial& mineral = surface.scenes[source - 1U]->materials.at(tag - 1U);
            m = mineral_material(mineral);
            seeThrough = mineral.kind == geo::OpticKind::Clear;
        } else {
            const Physical physical = physical_for(tag, p.solid->rocks);
            m.name = physical.name + (metal ? " metal " : " ") + std::to_string(step);
            m.roughness = (static_cast<float>(step) + 0.5F) / 8.0F;
            m.metallic = metal ? 1.0F : 0.0F;
            apply_physical(m, physical);
        }
        asset.submeshes.push_back({m.name, static_cast<std::uint32_t>(asset.indices.size()), static_cast<std::uint32_t>(list.size()),
                                   static_cast<std::uint32_t>(asset.materials.size())});
        asset.materials.push_back(std::move(m));
        asset.materialBindings.emplace_back();
        asset.indices.insert(asset.indices.end(), list.begin(), list.end());
        clear.push_back(seeThrough ? 1U : 0U);
    }
    if (std::find(clear.begin(), clear.end(), std::uint8_t{1U}) != clear.end())
        asset.crystals = std::make_shared<const CrystalOptics>(CrystalOptics{crystal_placements(p, use), std::move(clear), std::move(surface.crystal)});
    return asset;
}

} // namespace

std::string solid_graph_use_error(const SolidGraphUse& use) {
    if (!use.node.empty() && !good_name(use.node)) return "'" + use.node + "' is not a node name";
    if (!std::isfinite(use.cellMeters) || use.cellMeters < 0.0F) return "the cell size must be 0 or more";
    if (!std::isfinite(use.scale) || use.scale < 1.0e-4F || use.scale > 1.0e4F) return "the scale must be from 0.0001 to 10000";
    if (use.colorDetail > 3U) return "colorDetail must be from 0 to 3";
    if (use.dials.size() > 256U) return "at most 256 dials can be set";
    for (const auto& [name, value] : use.dials) {
        if (!good_name(name)) return "'" + name + "' is not a dial name";
        if (!std::isfinite(value)) return "dial '" + name + "' is not a number";
        if (std::count_if(use.dials.begin(), use.dials.end(), [&](const auto& d) { return d.first == name; }) > 1) return "dial '" + name + "' is set twice";
    }
    return {};
}

SolidGraphCookResult cook_solid_graph(
    std::string_view text, const SolidGraphUse& use, SolidGraphOutput output, std::uint64_t objectId, unsigned threads) {
    SolidGraphCookResult out;
    if (threads == 0U) threads = std::max(2U, std::thread::hardware_concurrency()) - 1U;
    try {
        Prepared p = prepare(text, use, output == SolidGraphOutput::Voxels ? kMaximumSolidGraphVoxelCells : kMaximumSolidGraphPolygonCells);
        if (output == SolidGraphOutput::Voxels) {
            out.voxels.emplace(cook_voxels(std::move(p), use, objectId, threads));
        } else {
            CookedPolygonAsset asset = cook_polygons(p, use, objectId, threads);
            asset.contentHash = polygon_asset_content_hash(asset);
            if (const auto valid = validate_polygon_asset(asset); !valid) throw std::runtime_error(valid.message);
            out.polygons.emplace(std::move(asset));
        }
    } catch (const geo::GraphError& e) {
        out.error = e.what();
    } catch (const std::bad_alloc&) {
        out.error = "not enough memory for this cell size";
    } catch (const std::exception& e) {
        out.error = e.what();
    }
    return out;
}

// ---- source strings ----------------------------------------------------------------------------

bool is_solid_graph_source(std::string_view source) noexcept {
    const std::string_view path = source.substr(0, source.find('?'));
    return path.size() > 6U && path.ends_with(".graph");
}

std::string format_solid_graph_source(const SolidGraphSource& s) {
    std::string out = s.path + (s.output == SolidGraphOutput::Polygons ? "?as=polygon" : "?as=voxel");
    if (s.objectId != 1U) out += "&id=" + std::to_string(s.objectId);
    if (!s.use.node.empty()) out += "&node=" + s.use.node;
    if (s.use.cellMeters != 0.0F) out += "&cell=" + number_text(s.use.cellMeters);
    if (s.use.scale != 1.0F) out += "&scale=" + number_text(s.use.scale);
    if (s.use.colorDetail != 0U) out += "&detail=" + std::to_string(s.use.colorDetail);
    for (const auto& [name, value] : s.use.dials) out += "&dial." + name + "=" + number_text(value);
    return out;
}

std::optional<SolidGraphSource> parse_solid_graph_source(std::string_view source, std::string* error) {
    const auto wrong = [&](std::string why) { if (error != nullptr) *error = std::move(why); return std::optional<SolidGraphSource>{}; };
    if (!is_solid_graph_source(source)) return wrong("not a .graph file");
    SolidGraphSource out;
    const std::size_t mark = source.find('?');
    out.path = std::string(source.substr(0, mark));
    std::string_view rest = mark == std::string_view::npos ? std::string_view{} : source.substr(mark + 1U);
    while (!rest.empty()) {
        const std::string_view item = rest.substr(0, rest.find('&'));
        rest = item.size() == rest.size() ? std::string_view{} : rest.substr(item.size() + 1U);
        const std::size_t equals = item.find('=');
        if (equals == std::string_view::npos) return wrong("'" + std::string(item) + "' is not setting=value");
        const std::string_view key = item.substr(0, equals), value = item.substr(equals + 1U);
        float number{};
        const auto r = std::from_chars(value.data(), value.data() + value.size(), number);
        const bool numeric = r.ec == std::errc{} && r.ptr == value.data() + value.size() && std::isfinite(number);
        if (key == "as") {
            if (value != "voxel" && value != "polygon") return wrong("'as' must be voxel or polygon");
            out.output = value == "polygon" ? SolidGraphOutput::Polygons : SolidGraphOutput::Voxels;
        } else if (key == "id") {
            const auto id = std::from_chars(value.data(), value.data() + value.size(), out.objectId);
            if (id.ec != std::errc{} || id.ptr != value.data() + value.size() || out.objectId == 0U) return wrong("'id' must be a whole number above 0");
        } else if (key == "node") {
            out.use.node = std::string(value);
        } else if (!numeric) {
            return wrong("'" + std::string(item) + "' needs a number");
        } else if (key == "cell") {
            out.use.cellMeters = number;
        } else if (key == "scale") {
            out.use.scale = number;
        } else if (key == "detail") {
            if (number < 0.0F || number > 3.0F || number != std::floor(number)) return wrong("'detail' must be 0, 1, 2 or 3");
            out.use.colorDetail = static_cast<std::uint32_t>(number);
        } else if (key.starts_with("dial.")) {
            out.use.dials.emplace_back(std::string(key.substr(5U)), number);
        } else {
            return wrong("unknown setting '" + std::string(key) + "'");
        }
    }
    if (std::string bad = solid_graph_use_error(out.use); !bad.empty()) return wrong(std::move(bad));
    return out;
}

std::uint64_t solid_graph_content_hash(std::span<const std::byte> fileBytes) noexcept {
    return game_save_content_hash(fileBytes) ^ (kSolidGraphRevision * 0x9E3779B97F4A7C15ULL);
}

} // namespace dve
