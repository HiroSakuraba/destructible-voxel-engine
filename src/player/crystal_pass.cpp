#include "crystal_pass.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <optional>

#include "dve/crystal_finder.hpp"
#include "dve/geology/specimen_presets.hpp"
#include "dve/render/voxel_surface_mesher.hpp"
#include "player_shader_blobs.hpp"

namespace dve::player {
namespace {

using rhi::ResourceState;
constexpr std::size_t kDrawStride = 768U;
constexpr std::size_t kLayers = 8U; // crystals in front of each other that still show each other
constexpr float kReflections = 8.0F;

struct Affine { // columns
    Float3 x{1.0F, 0.0F, 0.0F}, y{0.0F, 1.0F, 0.0F}, z{0.0F, 0.0F, 1.0F}, at{};
};
[[nodiscard]] Float3 turn(const Affine& a, Float3 v) noexcept {
    return {a.x.x * v.x + a.y.x * v.y + a.z.x * v.z, a.x.y * v.x + a.y.y * v.y + a.z.y * v.z, a.x.z * v.x + a.y.z * v.y + a.z.z * v.z};
}
[[nodiscard]] Float3 apply(const Affine& a, Float3 p) noexcept {
    const Float3 v = turn(a, p);
    return {v.x + a.at.x, v.y + a.at.y, v.z + a.at.z};
}
[[nodiscard]] Affine chain(const Affine& a, const Affine& b) noexcept { return {turn(a, b.x), turn(a, b.y), turn(a, b.z), apply(a, b.at)}; }
[[nodiscard]] Float3 crossed(Float3 a, Float3 b) noexcept { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
[[nodiscard]] float dotted(Float3 a, Float3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
[[nodiscard]] Affine inverse(const Affine& a) noexcept {
    const Float3 r0 = crossed(a.y, a.z), r1 = crossed(a.z, a.x), r2 = crossed(a.x, a.y);
    const float d = 1.0F / dotted(a.x, r0);
    Affine out{{r0.x * d, r1.x * d, r2.x * d}, {r0.y * d, r1.y * d, r2.y * d}, {r0.z * d, r1.z * d, r2.z * d}, {}};
    const Float3 back = turn(out, a.at);
    out.at = {-back.x, -back.y, -back.z};
    return out;
}
[[nodiscard]] Affine from_placement(const CrystalPlacement& p) noexcept { return {p.x, p.y, p.z, p.at}; }

struct DrawConstants {
    float worldRow[3][4], specimenRow[3][4], crystal[4], picture[4], blackLight[12], glow[8], band[8], lamps[72], rings[32];
};
static_assert(sizeof(DrawConstants) == 656U);
void rows(float (&out)[3][4], const Affine& a) noexcept {
    const float m[3][4]{{a.x.x, a.y.x, a.z.x, a.at.x}, {a.x.y, a.y.y, a.z.y, a.at.y}, {a.x.z, a.y.z, a.z.z, a.at.z}};
    std::memcpy(out, m, sizeof(m));
}

[[nodiscard]] std::vector<std::byte> code(std::span<const std::byte> blob) { return {blob.begin(), blob.end()}; }

[[nodiscard]] std::uint64_t voxel_key(Int3 v) noexcept {
    const auto part = [](std::int32_t i) { return static_cast<std::uint64_t>(static_cast<std::uint32_t>(i) & 0x1FFFFFU); };
    return part(v.x) | part(v.y) << 21U | part(v.z) << 42U;
}

void push_vertex(std::vector<float>& out, Float3 p, std::uint32_t crystal, Float3 n, float more = 0.0F) { // more: of a CrystalSkin
    out.insert(out.end(), {p.x, p.y, p.z, std::bit_cast<float>(crystal), n.x, n.y, n.z, more});
}

// The triangles of `asset` for which `keep` is 1, with only the corners they use
[[nodiscard]] CookedPolygonAsset subset(const CookedPolygonAsset& asset, const std::vector<std::uint8_t>& keep) {
    CookedPolygonAsset out;
    out.objectId = asset.objectId;
    out.materials = asset.materials;
    out.materialBindings = asset.materialBindings;
    out.images = asset.images;
    out.samplers = asset.samplers;
    out.textures = asset.textures;
    out.bounds = asset.bounds;
    std::vector<std::uint32_t> moved(asset.vertices.size(), CrystalOptics::kNone);
    for (const PolygonSubmesh& s : asset.submeshes) {
        PolygonSubmesh part = s;
        part.firstIndex = static_cast<std::uint32_t>(out.indices.size());
        for (std::uint32_t i = s.firstIndex; i + 2U < s.firstIndex + s.indexCount; i += 3U) {
            if (keep[i / 3U] == 0U) continue;
            for (std::uint32_t k = 0; k < 3U; ++k) {
                const std::uint32_t old = asset.indices[i + k];
                if (moved[old] == CrystalOptics::kNone) {
                    moved[old] = static_cast<std::uint32_t>(out.vertices.size());
                    out.vertices.push_back(asset.vertices[old]);
                }
                out.indices.push_back(moved[old]);
            }
        }
        part.indexCount = static_cast<std::uint32_t>(out.indices.size()) - part.firstIndex;
        if (part.indexCount > 0U) out.submeshes.push_back(part);
    }
    out.contentHash = polygon_asset_content_hash(out);
    return out;
}

} // namespace

// Buffers of one specimen, shared by every object that shows it
struct CrystalPass::Scene {
    explicit Scene(rhi::IDevice& d) : device(d) {}
    ~Scene() {
        std::string ignored;
        for (const rhi::BufferHandle b : {nodes, refs, prims, planes, tris, materials}) if (b) (void)device.destroy_buffer(b, &ignored);
    }
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;
    rhi::IDevice& device;
    std::shared_ptr<const geo::SpecimenScene> source; // keeps its address from being used again
    std::vector<geo::SpecimenPrimGPU> primData;
    bool hollow{}; // a bowl: a missing piece about as large as the crystal
    bool picture{}; // a plate that throws a picture (CrystalRelief)
    rhi::BufferHandle nodes, refs, prims, planes, tris, materials;
    std::size_t bytes[6]{};
    std::uint8_t shading{}; // Shading: which shader draws it
};

// The clear crystals of one specimen in one object
struct CrystalPass::Piece {
    std::shared_ptr<Scene> scene;
    Affine place;                 // specimen -> object metres
    rhi::BufferHandle ownPrims;   // when some crystals are gone
    rhi::BufferHandle vertices, indices;
    std::uint32_t indexCount{};
    Float3 lo{}, hi{};            // of the vertices, in the specimen
    rhi::BindGroupHandle group;
    std::uint64_t stamp{};        // never used twice
};

struct CrystalPass::Entry {
    Split split;
    std::vector<Piece> pieces;
    std::uint64_t lastFrame{};
    // What it was made from
    const CrystalOptics* optics{};
    const VoxelObject* voxels{};
    const CookedPolygonAsset* polygon{};
    std::uint64_t revision{};
    const VoxelMaterialDefinition* materials{};
    std::size_t materialCount{};
    Float3 cell{};
    float voxelMeters{1.0F};
    std::shared_ptr<const CrystalFinder> finder;
    std::unordered_map<std::uint64_t, std::uint32_t> crystalOf; // clear voxels seen so far
};

struct CrystalPass::Visible {
    Entry* entry{};
    std::array<float, 16> objectToWorld{};
    Float3 scale{1.0F, 1.0F, 1.0F};
    float voxel{}; // metres; 0 for polygons
    std::array<float, 8> glow{};
};

CrystalPass::CrystalPass(rhi::IDevice& device) : device_(device) {}

void CrystalPass::begin_frame() { visible_.clear(); ++frame_; }
bool CrystalPass::anything_to_draw() const noexcept { return !visible_.empty(); }

std::vector<CrystalLightSource> CrystalPass::light_sources() const {
    std::vector<CrystalLightSource> out;
    for (const Visible& v : visible_) {
        if (v.entry->optics == nullptr || !v.entry->optics->shadow) continue;
        const auto& m = v.objectToWorld;
        const Affine object{{m[0] * v.scale.x, m[1] * v.scale.x, m[2] * v.scale.x}, {m[4] * v.scale.y, m[5] * v.scale.y, m[6] * v.scale.y},
                            {m[8] * v.scale.z, m[9] * v.scale.z, m[10] * v.scale.z}, {m[12], m[13], m[14]}};
        for (const Piece& piece : v.entry->pieces) {
            const Affine world = chain(object, piece.place);
            CrystalLightSource s;
            const Scene& scene = *piece.scene;
            s.buffers = {scene.nodes, scene.refs, piece.ownPrims ? piece.ownPrims : scene.prims, scene.planes, scene.tris, scene.materials};
            std::copy(std::begin(scene.bytes), std::end(scene.bytes), s.bytes.begin());
            s.specimen = piece.stamp; s.crystals = static_cast<std::uint32_t>(scene.primData.size());
            s.hollow = scene.hollow; s.picture = scene.picture; s.floor = object.at.y;
            rows(s.worldRow, world); rows(s.specimenRow, inverse(world));
            for (std::size_t c = 0; c < 8U; ++c) s.corners[c] = apply(world, {c & 1U ? piece.hi.x : piece.lo.x, c & 2U ? piece.hi.y : piece.lo.y, c & 4U ? piece.hi.z : piece.lo.z});
            out.push_back(s);
        }
    }
    return out;
}

CrystalPass::~CrystalPass() {
    device_.before_reuse();
    std::string ignored;
    for (const rhi::BindGroupHandle g : transient_) (void)device_.destroy_bind_group(g, &ignored);
    transient_.clear();
    destroy_targets();
    for (auto& [id, entry] : entries_) release(*entry);
    entries_.clear();
    for (const rhi::GraphicsPipelineHandle p : {depthPipeline_, copyPipeline_, guidePipeline_}) if (p) (void)device_.destroy_graphics_pipeline(p, &ignored);
    for (const rhi::GraphicsPipelineHandle p : shadePipelines_) if (p) (void)device_.destroy_graphics_pipeline(p, &ignored);
    for (const rhi::BindGroupLayoutHandle l : {sceneLayout_, drawLayout_, copyLayout_}) if (l) (void)device_.destroy_bind_group_layout(l, &ignored);
    for (const rhi::BufferHandle b : {frameConstants_, drawConstants_, copyConstants_}) if (b) (void)device_.destroy_buffer(b, &ignored);
}

rhi::BufferHandle CrystalPass::store(const void* data, std::size_t bytes, rhi::BufferUsage usage, const char* name, std::string* error) {
    static constexpr std::array<std::byte, 512> kNothing{};
    const std::size_t size = std::max<std::size_t>(bytes, kNothing.size());
    const rhi::BufferHandle buffer = device_.create_buffer({size, usage | rhi::BufferUsage::CopyDestination, rhi::MemoryDomain::DeviceLocal, name, ResourceState::ShaderRead}, error);
    if (!buffer) return {};
    const std::span<const std::byte> content = bytes > 0U ? std::span(static_cast<const std::byte*>(data), bytes) : std::span<const std::byte>(kNothing);
    if (device_.write_buffer(buffer, 0U, content, error)) return buffer;
    (void)device_.destroy_buffer(buffer);
    return {};
}

namespace {
// Drivers translate a shader anew for every place a function is called from, and need more than twice as long for one twice as
// big. So each kind of stone has a shader of its own, and only a scene with several kinds takes the one that can do them all.
enum class Shading : std::uint8_t { Mixed, Solid, Clear, Gem, Opal };
Shading shading_of(const geo::SpecimenScene& s) {
    if (std::any_of(s.materials.begin(), s.materials.end(), [](const geo::SpecimenMaterial& m) { return m.effect == geo::GemEffect::Body; })) return Shading::Solid;
    std::optional<Shading> all; bool several = false;
    const auto add = [&](const geo::SpecimenMaterial& m) {
        if (m.kind != geo::OpticKind::Clear) return;
        const Shading one = !(m.reflections > 0.0F) ? Shading::Clear : m.effect == geo::GemEffect::Opal ? Shading::Opal : Shading::Gem;
        several = several || (all && *all != one); all = one;
    };
    for (const geo::SpecimenMaterial& m : s.materials) add(m);
    if (several) { // are they all in use?
        all.reset(); several = false;
        for (const auto& c : s.crystals) add(s.materials[c.material]);
    }
    return several ? Shading::Mixed : all.value_or(Shading::Clear);
}
} // namespace

std::shared_ptr<CrystalPass::Scene> CrystalPass::scene_for(const std::shared_ptr<const geo::SpecimenScene>& scene, std::string* error) {
    if (auto known = scenes_[scene.get()].lock()) return known;
    auto out = std::make_shared<Scene>(device_);
    out->source = scene; out->shading = static_cast<std::uint8_t>(shading_of(*scene));
    geo::SpecimenBuffers b = geo::pack_specimen(*scene);
    const std::vector<std::uint32_t> parents = geo::specimen_parents(*scene);
    for (std::size_t i = 0; i < parents.size() && i < b.prims.size(); ++i) b.prims[i].pad = std::bit_cast<float>(parents[i]);
    out->primData = b.prims;
    for (const auto& prim : b.prims) out->picture = out->picture || prim.spare < 0.0F;
    for (const auto& prim : b.prims) out->hollow = out->hollow || (prim.chip_count > 0U && b.planes[prim.flaw_start][3] > 0.75F * prim.half_width);
    bool made = true;
    const auto put = [&](rhi::BufferHandle& to, const auto& v, std::size_t slot, const char* name) {
        out->bytes[slot] = std::max<std::size_t>(v.size() * sizeof(v[0]), 512U);
        to = store(v.data(), v.size() * sizeof(v[0]), rhi::BufferUsage::Storage, name, error);
        made = made && static_cast<bool>(to);
    };
    put(out->nodes, b.nodes, 0U, "crystal nodes");
    put(out->refs, b.refs, 1U, "crystal refs");
    put(out->prims, b.prims, 2U, "crystal prims");
    put(out->planes, b.planes, 3U, "crystal planes");
    put(out->tris, b.tris, 4U, "crystal host rock");
    put(out->materials, b.materials, 5U, "crystal materials");
    if (!made) return nullptr;
    scenes_[scene.get()] = out;
    return out;
}

void CrystalPass::release(Entry& entry) {
    std::string ignored;
    for (Piece& p : entry.pieces) {
        if (p.group) (void)device_.destroy_bind_group(p.group, &ignored);
        for (const rhi::BufferHandle b : {p.ownPrims, p.vertices, p.indices}) if (b) (void)device_.destroy_buffer(b, &ignored);
    }
    entry.pieces.clear();
}

bool CrystalPass::upload(Mesh& mesh, std::string* error) {
    if (!mesh.mirror) mesh.mirror = std::make_unique<render::MeshRhiMirror>(device_);
    return mesh.asset.vertices.empty() || mesh.mirror->upload(mesh.asset, error);
}

bool CrystalPass::upload_pieces(Entry& entry, const CrystalOptics& optics, std::vector<std::vector<float>>& vertices,
                                std::vector<std::vector<std::uint32_t>>& indices, std::string* error) {
    for (std::size_t i = 0; i < optics.placements.size(); ++i) {
        if (indices[i].empty()) continue;
        Piece piece;
        piece.scene = scene_for(optics.placements[i].scene, error);
        if (!piece.scene) return false;
        piece.place = from_placement(optics.placements[i]);
        piece.indexCount = static_cast<std::uint32_t>(indices[i].size());
        piece.lo = {1.0e30F, 1.0e30F, 1.0e30F};
        piece.hi = {-1.0e30F, -1.0e30F, -1.0e30F};
        std::vector<std::uint8_t> present(piece.scene->primData.size(), entry.voxels == nullptr ? 1U : 0U);
        for (std::size_t v = 0; v + 7U < vertices[i].size(); v += 8U) {
            const float* p = &vertices[i][v];
            piece.lo = {std::min(piece.lo.x, p[0]), std::min(piece.lo.y, p[1]), std::min(piece.lo.z, p[2])};
            piece.hi = {std::max(piece.hi.x, p[0]), std::max(piece.hi.y, p[1]), std::max(piece.hi.z, p[2])};
        }
        // Crystals without a voxel left (or too small for one) are not there for the light either
        if (entry.voxels != nullptr) {
            for (const auto& [key, id] : entry.crystalOf)
                if (id != CrystalOptics::kNone && id >> CrystalOptics::kCrystalBits == i) present[id & ((1U << CrystalOptics::kCrystalBits) - 1U)] = 1U;
            // A crystal inside another has no voxel that can be seen: is there still one in it?
            if (entry.voxels->occupied_voxel_count() > 2'000'000U) for (std::size_t c = 0; c < piece.scene->source->crystals.size() && c < present.size(); ++c) {
                const auto& q = piece.scene->source->crystals[c]; constexpr int n = 12; const float size = 1.0F / entry.voxelMeters;
                for (int k = 0; k < n * n * n && present[c] == 0U; ++k) {
                    const auto part = [](int j) { return (static_cast<float>(j) + 0.5F) / static_cast<float>(n); };
                    const geo::Vec3 p{q.lo.x + (q.hi.x - q.lo.x) * part(k % n), q.lo.y + (q.hi.y - q.lo.y) * part(k / n % n), q.lo.z + (q.hi.z - q.lo.z) * part(k / (n * n))}; if (geo::crystal_distance(q, p) > 0.0F) continue;
                    const Float3 at = apply(piece.place, {p.x, p.y, p.z}); const auto cell = [&](float x) { return static_cast<std::int32_t>(std::floor(x * size)); };
                    if (optics.is_clear(entry.voxels->material_at({cell(at.x), cell(at.y), cell(at.z)}))) present[c] = 1U;
                }
            }
            std::vector<geo::SpecimenPrimGPU> prims = piece.scene->primData;
            bool changed = false;
            const auto& scene = *piece.scene->source;
            for (std::size_t c = 0; c < scene.crystals.size(); ++c) {
                if (present[c] != 0U || scene.materials[scene.crystals[c].material].kind != geo::OpticKind::Clear) continue;
                prims[c].plane_count = prims[c].chip_count = prims[c].flaw_count = 0U;
                prims[c].half_width = 0.0F;
                changed = true;
            }
            if (changed) {
                piece.ownPrims = store(prims.data(), prims.size() * sizeof(prims[0]), rhi::BufferUsage::Storage, "crystal prims left", error);
                if (!piece.ownPrims) return false;
            }
        }
        static std::uint64_t made = 0U; piece.stamp = ++made;
        entry.pieces.push_back(piece);
        Piece& kept = entry.pieces.back();
        kept.vertices = store(vertices[i].data(), vertices[i].size() * sizeof(float), rhi::BufferUsage::Vertex, "crystal faces", error);
        kept.indices = store(indices[i].data(), indices[i].size() * sizeof(std::uint32_t), rhi::BufferUsage::Index, "crystal face indices", error);
        if (!kept.vertices || !kept.indices) return false;
        const Scene& s = *kept.scene;
        rhi::BindGroupDesc group;
        group.layout = sceneLayout_;
        group.debugName = "crystal specimen";
        group.entries = {{0U, s.nodes, {}, 0U, s.bytes[0], {}}, {1U, s.refs, {}, 0U, s.bytes[1], {}},
                         {2U, kept.ownPrims ? kept.ownPrims : s.prims, {}, 0U, s.bytes[2], {}}, {3U, s.planes, {}, 0U, s.bytes[3], {}},
                         {4U, s.tris, {}, 0U, s.bytes[4], {}}, {5U, s.materials, {}, 0U, s.bytes[5], {}}};
        kept.group = device_.create_bind_group(group, error);
        if (!kept.group) return false;
    }
    return true;
}

bool CrystalPass::build_voxels(Entry& entry, const GameRenderObject& object, Float3 cell,
                               std::span<const VoxelMaterialDefinition> materials, std::string* error) {
    const CrystalOptics& optics = *object.crystals;
    const float size = object.voxelSizeMeters;
    if (!entry.finder) entry.finder = std::make_shared<const CrystalFinder>(optics.placements);

    // Which crystal does each clear voxel belong to? Remembered between changes of the object. Of an object with very
    // many voxels only those that can be seen are looked at; the ones inside just let light through.
    const bool every = object.voxels->occupied_voxel_count() <= 2'000'000U;
    const auto buried = [&](BrickKey key, const Brick& brick) {
        const auto full = [](const Brick* b) { return b != nullptr && b->occupied_count() == kBrickVoxelCount; };
        const auto next = [&](std::int32_t x, std::int32_t y, std::int32_t z) { return full(object.voxels->find_brick({key.x + x, key.y + y, key.z + z})); };
        return full(&brick) && next(1, 0, 0) && next(-1, 0, 0) && next(0, 1, 0) && next(0, -1, 0) && next(0, 0, 1) && next(0, 0, -1);
    };
    constexpr std::array<Int3, 6> sides{{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
    std::vector<Int3> clear, unknown; std::vector<std::uint8_t> open; // open: the sides of each that air touches, a bit each; of large objects only
    std::unordered_map<std::uint64_t, std::uint32_t> now;
    for (const auto& [key, brick] : object.voxels->bricks()) {
        if (!every && buried(key, brick)) continue;
        const auto& cells = brick.materials();
        for (std::size_t i = 0; i < cells.size(); ++i) {
            if (!optics.is_clear(cells[i])) continue;
            const Int3 l = local_from_index_unchecked(static_cast<std::uint16_t>(i));
            constexpr auto edge = static_cast<std::int32_t>(kBrickDim);
            const Int3 v{key.x * edge + l.x, key.y * edge + l.y, key.z * edge + l.z};
            if (!every) {
                constexpr auto last = edge - 1; std::uint8_t seen = 0U; std::size_t side = 0U;
                for (const Int3 s : sides) {
                    const auto bit = static_cast<std::uint8_t>(1U << side++); const Int3 n{l.x + s.x, l.y + s.y, l.z + s.z}; const bool within = n.x >= 0 && n.x <= last && n.y >= 0 && n.y <= last && n.z >= 0 && n.z <= last;
                    if (within ? cells[voxel_index_unchecked(n)] == kAirMaterial : !object.voxels->occupied_at({v.x + s.x, v.y + s.y, v.z + s.z})) seen |= bit;
                }
                if (seen == 0U) continue;
                open.push_back(seen);
            }
            clear.push_back(v);
            const auto known = entry.crystalOf.find(voxel_key(v));
            if (known != entry.crystalOf.end()) now.emplace(known->first, known->second); else unknown.push_back(v);
        }
    }
    std::vector<std::uint32_t> found(unknown.size());
    // A cut stone is one crystal: all of its voxels belong to it
    const bool one = optics.placements.size() == 1U && optics.placements[0].scene->crystals.size() == 1U && !optics.placements[0].scene->host;
    const auto look = [&](std::size_t from, std::size_t step) {
        for (std::size_t i = from; i < unknown.size(); i += step) {
            const Int3 v = unknown[i];
            found[i] = entry.finder->at({(static_cast<float>(v.x) + 0.5F) * size, (static_cast<float>(v.y) + 0.5F) * size, (static_cast<float>(v.z) + 0.5F) * size});
        }
    };
    const std::size_t workers = !one && unknown.size() > 4096U ? std::clamp<std::size_t>(std::thread::hardware_concurrency() / 2U, 1U, 8U) : 1U;
    {
        std::vector<std::jthread> team;
        for (std::size_t w = 1U; w < workers; ++w) team.emplace_back(look, w, workers);
        if (!one) look(0U, workers);
    }
    for (std::size_t i = 0; i < unknown.size(); ++i) now.emplace(voxel_key(unknown[i]), found[i]);
    entry.crystalOf = std::move(now);
    const auto crystal_at = [&](Int3 v) {
        const auto it = entry.crystalOf.find(voxel_key(v));
        return it == entry.crystalOf.end() ? CrystalOptics::kNone : it->second;
    };
    const auto lets_through = [&](Int3 v) { if (one) return true; const auto it = entry.crystalOf.find(voxel_key(v)); return it == entry.crystalOf.end() ? !every : it->second != CrystalOptics::kNone; };

    // The rest of the object, and the crystals alone for their shadow
    if (!entry.split.opaqueVoxels) entry.split.opaqueVoxels = std::make_unique<VoxelObject>(object.voxels->id());
    VoxelObject shadow(object.voxels->id());
    // The shadow of a large object is thrown by cubes four times as wide: still far finer than a shadow map shows
    constexpr std::int32_t coarse = 4, parts = static_cast<std::int32_t>(kBrickDim) / coarse;
    for (const auto& [key, brick] : object.voxels->bricks()) {
        if (!every) {
            const bool inside = buried(key, brick) && brick.encoding() == BrickEncoding::UniformSolid && optics.is_clear(brick.material(0U));
            const auto cut = [](std::int32_t v) { return v >= 0 ? v / coarse : -((coarse - 1 - v) / coarse); }; const BrickKey to{cut(key.x), cut(key.y), cut(key.z)}; BrickMutation put; // 4 bricks a side make one of the shadow
            for (std::int32_t k = 0; k < parts * parts * parts; ++k) {
                const Int3 part{k % parts, k / parts % parts, k / (parts * parts)}, l{part.x * coarse + coarse / 2, part.y * coarse + coarse / 2, part.z * coarse + coarse / 2}; constexpr auto edge = static_cast<std::int32_t>(kBrickDim);
                const MaterialId m = brick.material(static_cast<std::uint16_t>(voxel_index_unchecked(l)));
                if (inside || (optics.is_clear(m) && lets_through({key.x * edge + l.x, key.y * edge + l.y, key.z * edge + l.z}))) put.writes.push_back({static_cast<std::uint16_t>(voxel_index_unchecked({(key.x - to.x * coarse) * parts + part.x, (key.y - to.y * coarse) * parts + part.y, (key.z - to.z * coarse) * parts + part.z})), m});
            }
            if (!put.writes.empty()) (void)shadow.apply(to, put);
            if (inside && std::as_const(*entry.split.opaqueVoxels).find_brick(key) == nullptr) continue;
        }
        VoxelBrickSnapshot rest{key, 1U, brick.materials(), 0U}, taken{key, 1U, brick.materials(), 0U};
        constexpr auto edge = static_cast<std::int32_t>(kBrickDim);
        bool some = false;
        for (std::size_t i = 0; i < rest.materials.size(); ++i) {
            const Int3 l = local_from_index_unchecked(static_cast<std::uint16_t>(i));
            const bool through = optics.is_clear(rest.materials[i]) && lets_through({key.x * edge + l.x, key.y * edge + l.y, key.z * edge + l.z});
            (through ? rest : taken).materials[i] = kAirMaterial;
            some = some || through;
        }
        const Brick* old = std::as_const(*entry.split.opaqueVoxels).find_brick(key);
        if (!every && old == nullptr && std::all_of(rest.materials.begin(), rest.materials.end(), [](MaterialId m) { return m == kAirMaterial; })) continue;
        if (old == nullptr || old->materials() != rest.materials) {
            rest.generation = old == nullptr ? 1U : old->generation() + 1U;
            rest.contentHash = VoxelObject::brick_content_hash(rest.materials);
            if (!entry.split.opaqueVoxels->replace_brick(rest, error)) return false;
        }
        if (!some || !every) continue;
        taken.contentHash = VoxelObject::brick_content_hash(taken.materials);
        if (!shadow.replace_brick(taken, error)) return false;
    }
    render::VoxelSurfaceMeshOptions options;
    options.cellSizeMeters = cell;
    options.objectId = object.id;
    for (Mesh* mesh : {&entry.split.opaque, &entry.split.caster}) {
        const std::uint64_t before = mesh->asset.contentHash; const float wide = mesh == &entry.split.caster && !every ? static_cast<float>(coarse) : 1.0F; options.cellSizeMeters = {cell.x * wide, cell.y * wide, cell.z * wide};
        if (!render::build_voxel_surface_mesh(mesh == &entry.split.opaque ? *entry.split.opaqueVoxels : shadow, materials, options, mesh->asset, nullptr, error)) return false;
        if (before != 0U && before != mesh->asset.contentHash) forgotten_.push_back(before);
        if (!upload(*mesh, error)) return false;
    }

    // Outer faces of the clear voxels, each knowing its crystal
    std::vector<std::vector<float>> vertices(optics.placements.size());
    std::vector<std::vector<std::uint32_t>> indices(optics.placements.size());
    std::vector<Affine> back;
    for (const CrystalPlacement& p : optics.placements) back.push_back(inverse(from_placement(p)));
    if (!every) for (std::size_t place = 0; place < vertices.size(); ++place) { // room for them at once: they fill gigabytes
        std::size_t faces = 0; for (std::size_t i = 0; i < clear.size(); ++i) if (const std::uint32_t id = crystal_at(clear[i]); id != CrystalOptics::kNone && id >> CrystalOptics::kCrystalBits == place) faces += static_cast<std::size_t>(std::popcount(open[i]));
        vertices[place].reserve(faces * 32U); indices[place].reserve(faces * 6U);
    }
    // Cubes of a broken stone know which way its surface faces there, and how sharp it is: direction and code() in 24 bits
    std::vector<float> skins; if (std::any_of(optics.placements.begin(), optics.placements.end(), [](const CrystalPlacement& p) { return std::any_of(p.scene->crystals.begin(), p.scene->crystals.end(), [](const geo::SpecimenCrystal& c) { return c.skin != nullptr; }); })) {
        skins.assign(clear.size(), 0.0F); const std::size_t team_ = std::clamp<std::size_t>(std::thread::hardware_concurrency() / 2U, 1U, 4U); std::vector<std::jthread> team;
        for (std::size_t w = 0U; w < team_; ++w) team.emplace_back([&, w] { for (std::size_t i = w; i < clear.size(); i += team_) {
            const std::uint32_t id = crystal_at(clear[i]); if (id == CrystalOptics::kNone) continue; const std::size_t place = id >> CrystalOptics::kCrystalBits, one_ = id & ((1U << CrystalOptics::kCrystalBits) - 1U); const auto& c = optics.placements[place].scene->crystals[one_]; if (!c.skin) continue;
            if (std::none_of(sides.begin(), sides.end(), [&](Int3 s) { return !object.voxels->occupied_at({clear[i].x + s.x, clear[i].y + s.y, clear[i].z + s.z}); })) continue;
            const Float3 p = apply(back[place], {(static_cast<float>(clear[i].x) + 0.5F) * size, (static_cast<float>(clear[i].y) + 0.5F) * size, (static_cast<float>(clear[i].z) + 0.5F) * size}); const geo::Vec3 q = c.frame.to_local(geo::Vec3{p.x, p.y, p.z} - c.center); const auto it = c.skin->at(q, 0.03F); const geo::Vec3 n = c.frame.to_world(it.n);
            const float sum = std::abs(n.x) + std::abs(n.y) + std::abs(n.z); float a = n.x / sum, b = n.y / sum; if (n.z < 0.0F) { const float t = (1.0F - std::abs(b)) * (a < 0.0F ? -1.0F : 1.0F); b = (1.0F - std::abs(a)) * (b < 0.0F ? -1.0F : 1.0F); a = t; }
            const auto part = [](float x) { return static_cast<std::uint32_t>(std::clamp(x, 0.0F, 1.0F) * 255.0F + 0.5F); }; skins[i] = static_cast<float>(part(0.5F + 0.5F * a) << 16U | part(0.5F + 0.5F * b) << 8U | part(std::clamp(c.skin->code(q, it.ridge), 0.02F, 0.98F))); // the card interpolates it, which can be one or two off: at the very ends that would make a groove of what is polished
        } });
    }
    for (std::size_t at = 0; at < clear.size(); ++at) {
        const Int3 v = clear[at]; const std::uint32_t id = crystal_at(v); std::size_t side = 0U;
        if (id == CrystalOptics::kNone) continue;
        const std::size_t place = id >> CrystalOptics::kCrystalBits;
        const std::uint32_t crystal = id & ((1U << CrystalOptics::kCrystalBits) - 1U);
        for (const Int3 s : sides) {
            const std::size_t bit = side++; if (every ? object.voxels->occupied_at({v.x + s.x, v.y + s.y, v.z + s.z}) : (open[at] >> bit & 1U) == 0U) continue;
            const Float3 n{static_cast<float>(s.x), static_cast<float>(s.y), static_cast<float>(s.z)}, a{n.y, n.z, n.x}, b = crossed(n, a);
            const Float3 mid{(static_cast<float>(v.x) + 0.5F + 0.5F * n.x) * size, (static_cast<float>(v.y) + 0.5F + 0.5F * n.y) * size, (static_cast<float>(v.z) + 0.5F + 0.5F * n.z) * size};
            const auto first = static_cast<std::uint32_t>(vertices[place].size() / 8U);
            const Float3 normal = turn(back[place], n);
            for (int q = 0; q < 4; ++q) {
                const float i = (q == 0 || q == 3 ? -0.5F : 0.5F) * size, j = (q < 2 ? -0.5F : 0.5F) * size;
                push_vertex(vertices[place], apply(back[place], {mid.x + a.x * i + b.x * j, mid.y + a.y * i + b.y * j, mid.z + a.z * i + b.z * j}), crystal, normal, skins.empty() ? 0.0F : skins[at]);
            }
            indices[place].insert(indices[place].end(), {first, first + 1U, first + 2U, first, first + 2U, first + 3U});
        }
    }
    return upload_pieces(entry, optics, vertices, indices, error);
}

bool CrystalPass::build_polygons(Entry& entry, const CookedPolygonAsset& asset, std::string* error) {
    const CrystalOptics& optics = *asset.crystals;
    std::vector<std::vector<float>> vertices(optics.placements.size());
    std::vector<std::vector<std::uint32_t>> indices(optics.placements.size());
    std::vector<Affine> back;
    for (const CrystalPlacement& p : optics.placements) back.push_back(inverse(from_placement(p)));
    std::vector<std::uint8_t> through(asset.indices.size() / 3U, 0U);
    for (const PolygonSubmesh& s : asset.submeshes) {
        if (!optics.is_clear(s.materialIndex)) continue;
        for (std::uint32_t i = s.firstIndex; i + 2U < s.firstIndex + s.indexCount; i += 3U) {
            std::uint32_t id = CrystalOptics::kNone;
            for (std::uint32_t k = 0; k < 3U && id == CrystalOptics::kNone; ++k)
                if (asset.indices[i + k] < optics.vertexCrystal.size()) id = optics.vertexCrystal[asset.indices[i + k]];
            const std::size_t place = id >> CrystalOptics::kCrystalBits;
            if (id == CrystalOptics::kNone || place >= back.size()) continue; // stays opaque
            through[i / 3U] = 1U;
            for (std::uint32_t k = 0; k < 3U; ++k) {
                const PolygonVertex& v = asset.vertices[asset.indices[i + k]];
                indices[place].push_back(static_cast<std::uint32_t>(vertices[place].size() / 8U));
                push_vertex(vertices[place], apply(back[place], {v.position.x, v.position.y, v.position.z}), id & ((1U << CrystalOptics::kCrystalBits) - 1U),
                            turn(back[place], {v.normal.x, v.normal.y, v.normal.z}), v.texcoord1.x);
            }
        }
    }
    std::vector<std::uint8_t> solid(through.size());
    std::transform(through.begin(), through.end(), solid.begin(), [](std::uint8_t t) { return static_cast<std::uint8_t>(1U - t); });
    for (Mesh* mesh : {&entry.split.opaque, &entry.split.caster}) {
        const std::uint64_t before = mesh->asset.contentHash;
        mesh->asset = subset(asset, mesh == &entry.split.opaque ? solid : through);
        if (before != 0U && before != mesh->asset.contentHash) forgotten_.push_back(before);
        if (!upload(*mesh, error)) return false;
    }
    return upload_pieces(entry, optics, vertices, indices, error);
}

CrystalPass::Split* CrystalPass::split(const GameRenderObject& object, Float3 cell, const std::array<float, 16>& objectToWorld,
                                       std::span<const VoxelMaterialDefinition> materials, std::string* error) {
    auto& slot = entries_[object.id];
    if (!slot) slot = std::make_unique<Entry>();
    Entry& entry = *slot;
    entry.lastFrame = frame_;
    const std::uint64_t revision = object.voxels != nullptr ? object.voxels->revision() : polygon_geometry_key(*object.polygon);
    const bool same = entry.optics == object.crystals && entry.voxels == object.voxels && entry.polygon == object.polygon;
    if (!same || entry.revision != revision || entry.materials != materials.data() || entry.materialCount != materials.size() ||
        entry.cell.x != cell.x || entry.cell.y != cell.y || entry.cell.z != cell.z) {
        device_.before_reuse();
        release(entry);
        if (!same) { entry.finder.reset(); entry.crystalOf.clear(); entry.split.opaqueVoxels.reset(); }
        entry.optics = object.crystals;
        entry.voxels = object.voxels;
        entry.polygon = object.polygon;
        entry.revision = revision;
        entry.voxelMeters = object.voxelSizeMeters;
        entry.materials = materials.data();
        entry.materialCount = materials.size();
        entry.cell = cell;
        const bool built = object.voxels != nullptr ? build_voxels(entry, object, cell, materials, error) : build_polygons(entry, *object.polygon, error);
        if (!built) { entry.optics = nullptr; return nullptr; }
    }
    Visible seen;
    seen.entry = &entry;
    seen.objectToWorld = objectToWorld;
    seen.glow = object.crystalGlow; seen.glow[7] = object.heatCelsius;
    if (object.voxels != nullptr) { seen.scale = object.voxelScale; seen.voxel = object.voxelSizeMeters; }
    if (!entry.pieces.empty()) visible_.push_back(seen);
    return &entry.split;
}

CrystalPass::Split* CrystalPass::find(GameObjectId id) {
    const auto it = entries_.find(id);
    return it != entries_.end() && it->second->lastFrame == frame_ && it->second->optics != nullptr ? &it->second->split : nullptr;
}

std::vector<std::uint64_t> CrystalPass::prune() {
    bool idle = false;
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (it->second->lastFrame == frame_) { ++it; continue; }
        if (!idle) { device_.before_reuse(); idle = true; }
        for (const Mesh* mesh : {&it->second->split.opaque, &it->second->split.caster}) if (mesh->asset.contentHash != 0U) forgotten_.push_back(mesh->asset.contentHash);
        release(*it->second);
        it = entries_.erase(it);
    }
    std::erase_if(scenes_, [](const auto& s) { return s.second.expired(); });
    return std::exchange(forgotten_, {});
}

rhi::PipelineBuildState CrystalPass::prepare(bool wait, bool guide, const CrystalOptics& optics, std::string* error) {
    if (!sceneLayout_ && !create(error)) return rhi::PipelineBuildState::Failed;
    // Drivers need long for each of these shaders, so only what is there is made ready
    struct Kind { const char* name; std::span<const std::byte> (*shader)() noexcept; };
    static constexpr std::array<Kind, 5> kinds{{{"clear crystals and gems", shader_blobs::player_crystal_ps}, {"solid stones", shader_blobs::player_stone_ps},
        {"clear crystals", shader_blobs::player_clear_ps}, {"gems", shader_blobs::player_gem_ps}, {"opals", shader_blobs::player_opal_ps}}};
    std::array<bool, kinds.size()> needed{};
    for (const auto& p : optics.placements) if (p.scene) needed[static_cast<std::size_t>(shading_of(*p.scene))] = true;
    const auto crystal_desc = [this](const char* name, std::span<const std::byte> fragment) {
        rhi::GraphicsPipelineDesc desc;
        desc.debugName = name;
        desc.vertexBytecode = code(shader_blobs::player_crystal_vs());
        desc.fragmentBytecode = code(fragment);
        desc.bindGroupLayouts = {sceneLayout_, drawLayout_};
        desc.vertexBuffer = rhi::VertexBufferLayoutDesc{32U, false};
        desc.vertexAttributes = {{0U, rhi::VertexFormat::Float4, 0U}, {1U, rhi::VertexFormat::Float4, 16U}};
        desc.colorFormat = rhi::TextureFormat::RGBA16Float;
        desc.depthFormat = rhi::TextureFormat::D32Float;
        desc.cullMode = rhi::CullMode::Disabled;
        desc.depthTest = true;
        desc.depthWrite = false;
        return desc;
    };
    // All of them are started first, so the driver makes them at the same time
    for (std::size_t i = 0; i < kinds.size(); ++i) {
        if (!needed[i] || shadePipelines_[i]) continue;
        if (!(shadePipelines_[i] = wait ? device_.create_graphics_pipeline(crystal_desc(kinds[i].name, kinds[i].shader()), error)
                                        : device_.create_graphics_pipeline_async(crystal_desc(kinds[i].name, kinds[i].shader()), error)))
            return rhi::PipelineBuildState::Failed;
    }
    if (guide && !guidePipeline_ &&
        !(guidePipeline_ = device_.create_graphics_pipeline(crystal_desc("clear crystals for a denoiser", shader_blobs::player_crystal_guide_ps()), error)))
        return rhi::PipelineBuildState::Failed;
    // Every pipeline draw() binds is answered for here, the picture copy and the depth one
    // included: a driver that refuses one of these shaders is learned of now, while the
    // object can still be drawn opaque, and not when the frame is submitted. With `wait`
    // the answer is waited for (the compiles above already run side by side); without it,
    // Building leaves the object opaque until a later frame.
    auto result = rhi::PipelineBuildState::Ready;
    const auto check = [this, wait, error, &result](rhi::GraphicsPipelineHandle pipeline) {
        const auto state = wait ? device_.wait_graphics_pipeline(pipeline, error)
                                : device_.graphics_pipeline_state(pipeline, error);
        if (state == rhi::PipelineBuildState::Building) result = state;
        if (state == rhi::PipelineBuildState::Failed && error != nullptr && error->empty())
            *error = "the driver would not make a crystal shader";
        return state != rhi::PipelineBuildState::Failed;
    };
    if (!check(copyPipeline_) || !check(depthPipeline_) || (guide && !check(guidePipeline_)))
        return rhi::PipelineBuildState::Failed;
    for (std::size_t i = 0; i < kinds.size(); ++i)
        if (needed[i] && !check(shadePipelines_[i])) return rhi::PipelineBuildState::Failed;
    return result;
}

bool CrystalPass::create(std::string* error) {
    using rhi::BindingType;
    using rhi::ShaderStage;
    rhi::BindGroupLayoutDesc scene;
    scene.debugName = "crystal specimen layout";
    for (std::uint32_t i = 0; i < 6U; ++i) scene.bindings.push_back({i, BindingType::StorageBufferReadOnly, ShaderStage::Fragment});
    rhi::BindGroupLayoutDesc draw;
    draw.debugName = "crystal draw layout";
    draw.bindings = {{0U, BindingType::UniformBuffer, ShaderStage::Vertex | ShaderStage::Fragment}, {1U, BindingType::UniformBuffer, ShaderStage::Vertex | ShaderStage::Fragment}};
    for (std::uint32_t i = 2U; i < 7U; ++i) draw.bindings.push_back({i, BindingType::SampledTexture, ShaderStage::Fragment});
    rhi::BindGroupLayoutDesc copy;
    copy.debugName = "crystal copy layout";
    copy.bindings = {{0U, BindingType::SampledTexture, ShaderStage::Fragment}, {1U, BindingType::SampledTexture, ShaderStage::Fragment}, {2U, BindingType::UniformBuffer, ShaderStage::Fragment}};
    drawLayout_ = device_.create_bind_group_layout(draw, error);
    copyLayout_ = device_.create_bind_group_layout(copy, error);
    frameConstants_ = device_.create_buffer({render::kLiveFrameConstantBytes, rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload, "crystal frame constants", ResourceState::ShaderRead}, error);
    copyConstants_ = device_.create_buffer({256U, rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload, "crystal copy constants", ResourceState::ShaderRead}, error);
    if (!drawLayout_ || !copyLayout_ || !frameConstants_ || !copyConstants_) return false;

    rhi::GraphicsPipelineDesc desc;
    desc.debugName = "crystal picture copy";
    desc.vertexBytecode = code(shader_blobs::player_present_vs());
    desc.fragmentBytecode = code(shader_blobs::player_crystal_copy_ps());
    desc.bindGroupLayouts = {copyLayout_};
    desc.colorFormat = rhi::TextureFormat::RGBA16Float;
    desc.depthFormat = std::nullopt;
    desc.cullMode = rhi::CullMode::Disabled;
    desc.depthTest = false;
    desc.depthWrite = false;
    copyPipeline_ = device_.create_graphics_pipeline(desc, error);
    if (!copyPipeline_) return false;
    const rhi::BindGroupLayoutHandle sceneLayout = device_.create_bind_group_layout(scene, error);
    if (!sceneLayout) return false;
    desc.vertexBytecode = code(shader_blobs::player_crystal_vs());
    desc.bindGroupLayouts = {sceneLayout, drawLayout_};
    desc.vertexBuffer = rhi::VertexBufferLayoutDesc{32U, false};
    desc.vertexAttributes = {{0U, rhi::VertexFormat::Float4, 0U}, {1U, rhi::VertexFormat::Float4, 16U}};
    desc.depthFormat = rhi::TextureFormat::D32Float;
    desc.depthTest = true;
    desc.debugName = "clear crystals depth";
    desc.fragmentBytecode = code(shader_blobs::player_crystal_depth_ps());
    desc.colorFormat = std::nullopt;
    desc.depthWrite = true;
    depthPipeline_ = device_.create_graphics_pipeline(desc, error);
    if (!depthPipeline_) { (void)device_.destroy_bind_group_layout(sceneLayout); return false; }
    sceneLayout_ = sceneLayout; // last: marks the pass as usable
    return true;
}

void CrystalPass::finish_last_frame() {
    if (!fence_) return;
    std::string ignored;
    device_.before_reuse();
    fence_ = {};
    for (const rhi::BindGroupHandle g : transient_) (void)device_.destroy_bind_group(g, &ignored);
    transient_.clear();
}

void CrystalPass::destroy_targets() {
    finish_last_frame();
    std::string ignored;
    if (copyGroup_) (void)device_.destroy_bind_group(copyGroup_, &ignored);
    if (behindView_) (void)device_.destroy_texture_view(behindView_, &ignored);
    if (behind_) (void)device_.destroy_texture(behind_, &ignored);
    copyGroup_ = {}; behindView_ = {}; behind_ = {};
    width_ = height_ = 0U;
}

bool CrystalPass::ensure_targets(const Frame& frame, std::string* error) {
    if (behind_ && width_ == frame.width && height_ == frame.height) return true;
    device_.before_reuse();
    destroy_targets();
    rhi::TextureDesc color;
    color.format = rhi::TextureFormat::RGBA16Float;
    color.width = frame.width; color.height = frame.height;
    color.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::Sampled;
    color.initialState = ResourceState::ShaderRead;
    color.debugName = "picture behind crystals";
    behind_ = device_.create_texture(color, error);
    if (!behind_) return false;
    behindView_ = device_.create_texture_view({behind_, 0U, 1U, 0U, 1U, "picture behind crystals view"}, error);
    if (!behindView_) return false;
    rhi::BindGroupDesc group;
    group.layout = copyLayout_;
    group.debugName = "crystal picture copy";
    group.entries = {{0U, {}, frame.colorView, 0U, 0U, frame.sampler}, {1U, {}, frame.depthView, 0U, 0U, frame.sampler}, {2U, copyConstants_, {}, 0U, 256U, {}}};
    copyGroup_ = device_.create_bind_group(group, error);
    if (!copyGroup_) return false;
    width_ = frame.width;
    height_ = frame.height;
    return true;
}

bool CrystalPass::draw(const Frame& f, std::string* error) {
    triangles_ = 0U;
    if (visible_.empty()) return true;
    finish_last_frame();
    if (!ensure_targets(f, error)) return false;

    struct Item { const Piece* piece; DrawConstants constants; float distance; std::array<float, 4> rect; std::size_t layer; };
    std::vector<Item> items;
    for (const Visible& v : visible_) {
        const auto& m = v.objectToWorld;
        const Affine object{{m[0] * v.scale.x, m[1] * v.scale.x, m[2] * v.scale.x}, {m[4] * v.scale.y, m[5] * v.scale.y, m[6] * v.scale.y},
                            {m[8] * v.scale.z, m[9] * v.scale.z, m[10] * v.scale.z}, {m[12], m[13], m[14]}};
        for (const Piece& piece : v.entry->pieces) {
            const Affine world = chain(object, piece.place);
            Item item{&piece, {}, 0.0F, {1.0F, 1.0F, -1.0F, -1.0F}, 0U};
            bool behindCamera = false, infront = false;
            for (int c = 0; c < 8; ++c) {
                const Float3 p = apply(world, {c & 1 ? piece.hi.x : piece.lo.x, c & 2 ? piece.hi.y : piece.lo.y, c & 4 ? piece.hi.z : piece.lo.z});
                const auto& k = f.viewProjection;
                const float w = k[3] * p.x + k[7] * p.y + k[11] * p.z + k[15];
                if (w <= 1.0e-4F) { behindCamera = true; continue; }
                infront = true;
                const float x = (k[0] * p.x + k[4] * p.y + k[8] * p.z + k[12]) / w, y = (k[1] * p.x + k[5] * p.y + k[9] * p.z + k[13]) / w;
                item.rect = {std::min(item.rect[0], x), std::min(item.rect[1], y), std::max(item.rect[2], x), std::max(item.rect[3], y)};
            }
            if (!infront) continue;
            if (behindCamera) item.rect = {-1.0F, -1.0F, 1.0F, 1.0F};
            if (item.rect[0] >= 1.0F || item.rect[1] >= 1.0F || item.rect[2] <= -1.0F || item.rect[3] <= -1.0F) continue;
            const Float3 mid = apply(world, {(piece.lo.x + piece.hi.x) * 0.5F, (piece.lo.y + piece.hi.y) * 0.5F, (piece.lo.z + piece.hi.z) * 0.5F});
            const Float3 away{mid.x - f.camera.x, mid.y - f.camera.y, mid.z - f.camera.z};
            item.distance = std::sqrt(dotted(away, away));
            rows(item.constants.worldRow, world);
            rows(item.constants.specimenRow, inverse(world));
            const float metres = std::cbrt(std::abs(dotted(world.x, crossed(world.y, world.z))));
            const float voxel = v.voxel > 0.0F ? v.voxel * std::cbrt(std::abs(v.scale.x * v.scale.y * v.scale.z)) / metres : 0.0F;
            const DrawConstants& constants = item.constants;
            const float crystal[4]{voxel, metres, 2.0F * std::tan(0.5F * f.verticalFieldOfViewRadians) / static_cast<float>(f.height), kReflections};
            const float picture[4]{static_cast<float>(f.width), static_cast<float>(f.height), 0.0F, 0.0F};
            std::memcpy(const_cast<float*>(constants.crystal), crystal, sizeof(crystal));
            std::memcpy(const_cast<float*>(constants.picture), picture, sizeof(picture));
            std::memcpy(const_cast<float*>(constants.blackLight), f.blackLight.data(), sizeof(constants.blackLight));
            std::memcpy(const_cast<float*>(constants.glow), v.glow.data(), sizeof(constants.glow));
            const std::array<float, 8> band{f.band[0], f.band[1], f.band[2], f.band[3], f.bandMore[0], f.bandMore[1], f.bandMore[2], f.bandMore[3]};
            std::memcpy(const_cast<float*>(constants.band), band.data(), sizeof(constants.band));
            std::memcpy(const_cast<float*>(constants.lamps), f.lamps.data(), sizeof(constants.lamps));
            std::memcpy(const_cast<float*>(constants.rings), f.rings.data(), sizeof(constants.rings));
            items.push_back(item);
        }
    }
    if (items.empty()) return true;
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.distance > b.distance; });
    // Crystals that cover others see them in a fresh copy of the picture
    std::size_t layer = 0U, layerStart = 0U;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& r = items[i].rect;
        for (std::size_t k = layerStart; k < i && layer + 1U < kLayers; ++k) {
            const auto& o = items[k].rect;
            if (r[0] < o[2] && o[0] < r[2] && r[1] < o[3] && o[1] < r[3]) { ++layer; layerStart = i; break; }
        }
        items[i].layer = layer;
    }

    struct { std::array<float, 16> inverse; std::array<float, 4> camera; } copy{f.inverseViewProjection, {f.camera.x, f.camera.y, f.camera.z, 1.0F}};
    std::vector<std::byte> draws(items.size() * kDrawStride);
    for (std::size_t i = 0; i < items.size(); ++i) std::memcpy(draws.data() + i * kDrawStride, &items[i].constants, sizeof(DrawConstants));
    if (drawConstants_) (void)device_.destroy_buffer(drawConstants_);
    drawConstants_ = device_.create_buffer({draws.size(), rhi::BufferUsage::Constant, rhi::MemoryDomain::Upload, "crystal draw constants", ResourceState::ShaderRead}, error);
    if (!drawConstants_ || !device_.write_buffer(drawConstants_, 0U, draws, error) ||
        !device_.write_buffer(frameConstants_, 0U, f.liveConstants, error) ||
        !device_.write_buffer(copyConstants_, 0U, std::as_bytes(std::span(&copy, 1U)), error)) return false;
    std::vector<rhi::BindGroupHandle> groups;
    for (std::size_t i = 0; i < items.size(); ++i) {
        rhi::BindGroupDesc group;
        group.layout = drawLayout_;
        group.debugName = "crystal draw";
        group.entries = {{0U, frameConstants_, {}, 0U, render::kLiveFrameConstantBytes, {}}, {1U, drawConstants_, {}, i * kDrawStride, kDrawStride, {}},
                         {2U, {}, behindView_, 0U, 0U, f.sampler}, {3U, {}, f.lighting->diffuseIrradianceView, 0U, 0U, f.lighting->sampler},
                         {4U, {}, f.lighting->specularPrefilterView, 0U, 0U, f.lighting->sampler},
                         {5U, {}, f.shadows->depthAtlasView, 0U, 0U, f.shadows->comparisonSampler},
                         {6U, {}, f.shadows->dynamicDepthAtlasView, 0U, 0U, f.shadows->comparisonSampler}};
        const rhi::BindGroupHandle made = device_.create_bind_group(group, error);
        if (!made) return false;
        groups.push_back(made);
        transient_.push_back(made);
    }

    if (f.guide && !guidePipeline_) { // prepare() makes it ready; without that there is nothing to draw with
        if (error != nullptr) *error = "crystal guide shader was not prepared";
        return false;
    }
    const auto first = [&](const Piece& p) { return shadePipelines_[p.scene->shading]; };
    const rhi::CommandListHandle commands = device_.begin_commands(rhi::QueueKind::Graphics, "clear crystals", error);
    if (!commands) return false;
    const auto change = [&](rhi::TextureHandle t, ResourceState from, ResourceState to) { return !t || device_.transition_texture(commands, t, from, to, error); };
    const auto view = [&] {
        return device_.set_viewport(commands, {0.0F, 0.0F, static_cast<float>(f.width), static_cast<float>(f.height), 0.0F, 1.0F}, error) &&
               device_.set_scissor(commands, {0, 0, f.width, f.height}, error);
    };
    if (!change(f.shadows->depthAtlas, ResourceState::DepthWrite, ResourceState::ShaderRead) ||
        !change(f.shadows->dynamicDepthAtlas, ResourceState::DepthWrite, ResourceState::ShaderRead)) return false;
    for (std::size_t from = 0; from < items.size();) {
        std::size_t to = from;
        while (to < items.size() && items[to].layer == items[from].layer) ++to;
        // The picture so far
        if (!change(f.color, ResourceState::RenderTarget, ResourceState::ShaderRead) || !change(f.depth, ResourceState::DepthWrite, ResourceState::ShaderRead) ||
            !change(behind_, ResourceState::ShaderRead, ResourceState::RenderTarget)) return false;
        rhi::RenderPassDesc pass;
        pass.debugName = "crystal picture copy";
        pass.colors.push_back({behind_, true, 0.0F, 0.0F, 0.0F, 0.0F});
        if (!device_.begin_render_pass(commands, pass, error) || !device_.bind_graphics_pipeline(commands, copyPipeline_, error) ||
            !device_.bind_graphics_bind_group(commands, 0U, copyGroup_, error) || !view() ||
            !device_.bind_index_buffer(commands, f.triangle, 0U, rhi::IndexFormat::Uint32, error) ||
            !device_.draw_indexed(commands, 3U, 1U, 0U, 0, 0U, error) || !device_.end_render_pass(commands, error)) return false;
        if (!change(f.color, ResourceState::ShaderRead, ResourceState::RenderTarget) || !change(f.depth, ResourceState::ShaderRead, ResourceState::DepthWrite) ||
            !change(behind_, ResourceState::RenderTarget, ResourceState::ShaderRead)) return false;
        for (const bool shade : {false, true}) {
            pass = {};
            pass.debugName = shade ? "clear crystals" : "clear crystals depth";
            if (shade) pass.colors.push_back({f.color, false, 0.0F, 0.0F, 0.0F, 1.0F});
            pass.depth = rhi::RenderPassDepthAttachment{f.depth, false, 1.0F};
            if (!device_.begin_render_pass(commands, pass, error) || !device_.bind_graphics_pipeline(commands, !shade ? depthPipeline_ : f.guide ? guidePipeline_ : first(*items[from].piece), error) || !view()) return false;
            rhi::GraphicsPipelineHandle bound = first(*items[from].piece);
            for (std::size_t i = from; i < to; ++i) {
                const Piece& p = *items[i].piece;
                if (shade && !f.guide && first(p) != bound) { bound = first(p); if (!device_.bind_graphics_pipeline(commands, bound, error)) return false; }
                if (!device_.bind_graphics_bind_group(commands, 0U, p.group, error) || !device_.bind_graphics_bind_group(commands, 1U, groups[i], error) ||
                    !device_.bind_vertex_buffer(commands, 0U, p.vertices, 0U, 32U, error) ||
                    !device_.bind_index_buffer(commands, p.indices, 0U, rhi::IndexFormat::Uint32, error) ||
                    !device_.draw_indexed(commands, p.indexCount, 1U, 0U, 0, 0U, error)) return false;
                if (shade) triangles_ += p.indexCount / 3U;
            }
            if (!device_.end_render_pass(commands, error)) return false;
        }
        from = to;
    }
    if (!change(f.shadows->depthAtlas, ResourceState::ShaderRead, ResourceState::DepthWrite) ||
        !change(f.shadows->dynamicDepthAtlas, ResourceState::ShaderRead, ResourceState::DepthWrite)) return false;
    fence_ = device_.submit(commands, error);
    return static_cast<bool>(fence_);
}

} // namespace dve::player
