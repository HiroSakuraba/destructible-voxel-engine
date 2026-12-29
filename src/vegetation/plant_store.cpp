// Grown plants kept as files, so that a landscape is there at once the next time (docs/VEGETATION.md, "Grown plants on disk").
#include "dve/vegetation.hpp"
#include "plant_growers_hash.hpp" // generated: changes with every file of the generators

#include <algorithm>
#include <bit>
#include <cmath>
#include <cctype>
#include <cstring>
#include <fstream>
#include <mutex>
#include <random>
#include <type_traits>
#include <utility>

namespace dve::vegetation {
namespace {

constexpr std::uint32_t kMagic = 0x54504C44U, kVersion = 1U; // "DLPT"
std::mutex storeMutex; PlantStore store;

std::uint64_t mix(std::uint64_t h, const void* data, std::size_t size) {
    const auto* p = static_cast<const unsigned char*>(data);
    for (; size >= 8U; p += 8, size -= 8U) { std::uint64_t word; std::memcpy(&word, p, 8U); h = std::rotl((h ^ word) * 0x9E3779B97F4A7C15ULL, 29) + 0xD6E8FEB86659FD93ULL; }
    for (; size > 0U; ++p, --size) h = (h ^ *p) * 0x100000001B3ULL;
    return h ^ (h >> 31U);
}

struct Writer {
    static constexpr bool reading = false; std::vector<std::byte> out; bool good{true};
    void raw(const void* data, std::size_t size) { const auto* p = static_cast<const std::byte*>(data); out.insert(out.end(), p, p + size); }
    template <class T> void operator()(T& v) requires(std::is_arithmetic_v<T> || std::is_enum_v<T>) { raw(&v, sizeof v); }
    void operator()(bool& v) { const std::uint8_t b = v ? 1U : 0U; raw(&b, 1U); }
    void operator()(std::string& s) { std::uint64_t n = s.size(); (*this)(n); raw(s.data(), s.size()); }
    template <class T> void block(std::vector<T>& v) { static_assert(std::is_trivially_copyable_v<T>); std::uint64_t n = v.size(); (*this)(n); raw(v.data(), n * sizeof(T)); }
    template <class T, class F> void each(std::vector<T>& v, F&& f, std::size_t = 1U) { std::uint64_t n = v.size(); (*this)(n); for (T& x : v) f(x); }
};
struct Reader {
    static constexpr bool reading = true; std::span<const std::byte> in; bool good{true};
    void raw(void* data, std::size_t size) { if (!good || size > in.size()) { good = false; return; } if (size > 0U) std::memcpy(data, in.data(), size); in = in.subspan(size); }
    template <class T> void operator()(T& v) requires(std::is_arithmetic_v<T> || std::is_enum_v<T>) { raw(&v, sizeof v); }
    void operator()(bool& v) { std::uint8_t b = 0U; raw(&b, 1U); v = b != 0U; }
    void operator()(std::string& s) { std::uint64_t n = 0U; (*this)(n); if (n > in.size()) { good = false; return; } s.resize(static_cast<std::size_t>(n)); raw(s.data(), s.size()); }
    template <class T> void block(std::vector<T>& v) { static_assert(std::is_trivially_copyable_v<T>); std::uint64_t n = 0U; (*this)(n); if (n > in.size() / sizeof(T)) { good = false; return; } v.resize(static_cast<std::size_t>(n)); raw(v.data(), v.size() * sizeof(T)); }
    // `least` is the fewest bytes one element can take in the file, so a count cannot claim
    // far more memory than the file itself holds.
    template <class T, class F> void each(std::vector<T>& v, F&& f, std::size_t least = 1U) { std::uint64_t n = 0U; (*this)(n); if (n > in.size() / least) { good = false; return; } v.resize(static_cast<std::size_t>(n)); for (T& x : v) f(x); }
};

template <class S> void take(S& s, Float3& v) { s(v.x); s(v.y); s(v.z); }
template <class S> void take(S& s, PlantMap& m) { s(m.format); s(m.width); s(m.height); s(m.levels); s.block(m.texels); }
template <class S> void take(S& s, PlantAsset& p) {
    s(p.species);
    s.each(p.materials, [&](PlantMaterial& m) {
        s(m.leaf); s(m.roughness); s(m.wax); s(m.translucence); s(m.fuzz); s(m.thin); s(m.ages); s(m.relief); s(m.metal); s(m.gathered); s(m.soak); s(m.skin); s(m.depth);
        take(s, m.baseColor); take(s, m.normal); take(s, m.mask); s(m.plain.width); s(m.plain.height); s.block(m.plain.color); s.block(m.plain.scatter); take(s, m.scatter);
    }, 145U);
    s.each(p.levels, [&](PlantLevel& l) { s.block(l.vertices); s.block(l.indices); s.block(l.draws); s(l.minimumPixels); }, 28U);
    auto& q = p.picture; s(q.views); s(q.halfWidth); s(q.bottom); s(q.top); take(s, q.color); take(s, q.normal); take(s, q.scatter);
    auto& a = p.autumn; s(a.season); s(a.spread); s(a.yellow); s(a.orange); s(a.red); s(a.purple); s(a.brown); s(a.wear); s(a.curl); s(a.shed); s(a.tiles); s(a.sized); s(a.still);
    s.block(p.tips); s(p.damp); s(p.stone); s(p.sunk); s(p.square); s(p.drawn); s(p.crevices); take(s, p.minimum); take(s, p.maximum); s(p.heightMeters);
}

// What a file says must fit together before anything is drawn from it. The checksum only
// catches damage, so a made-up file must not be able to claim sizes its bytes do not hold.
bool sound(const PlantAsset& p) {
    if (p.levels.empty() || p.materials.empty()) return false;
    const auto finite3 = [](Float3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
    if (!std::isfinite(p.heightMeters) || !finite3(p.minimum) || !finite3(p.maximum) ||
        !std::isfinite(p.picture.halfWidth) || !std::isfinite(p.picture.bottom) || !std::isfinite(p.picture.top)) return false;
    const auto map = [](const PlantMap& m) {
        if (static_cast<std::uint8_t>(m.format) > static_cast<std::uint8_t>(PlantMapFormat::Bc5)) return false;
        if (m.texels.empty()) return m.width == 0U && m.height == 0U;
        if (m.width == 0U || m.height == 0U || m.levels == 0U || m.levels > 32U || m.width > 16384U || m.height > 16384U) return false;
        // Every level the file claims must be there, at the size its format takes
        std::uint64_t need = 0U; std::uint32_t w = m.width, h = m.height;
        for (std::uint32_t level = 0U; level < m.levels; ++level) {
            need += (m.format == PlantMapFormat::Bc3 || m.format == PlantMapFormat::Bc3Srgb || m.format == PlantMapFormat::Bc5)
                        ? static_cast<std::uint64_t>((w + 3U) / 4U) * ((h + 3U) / 4U) * 16U
                        : static_cast<std::uint64_t>(w) * h * 4U;
            w = std::max(w / 2U, 1U); h = std::max(h / 2U, 1U);
        }
        return m.texels.size() >= need;
    };
    for (const PlantMaterial& m : p.materials) {
        if (!map(m.baseColor) || !map(m.normal) || !map(m.mask) || !map(m.scatter)) return false;
        const std::uint64_t plain = static_cast<std::uint64_t>(m.plain.width) * m.plain.height * 4U;
        if (m.plain.color.size() != plain || (!m.plain.scatter.empty() && m.plain.scatter.size() != plain)) return false;
        for (const float v : {m.roughness, m.wax, m.translucence, m.fuzz, m.thin, m.relief, m.soak, m.depth}) if (!std::isfinite(v)) return false;
    }
    if (!map(p.picture.color) || !map(p.picture.normal) || !map(p.picture.scatter)) return false;
    for (const PlantLevel& l : p.levels) {
        if (!std::isfinite(l.minimumPixels)) return false;
        for (const PlantDraw& d : l.draws) if (d.material >= p.materials.size() || d.firstIndex > l.indices.size() || d.indexCount > l.indices.size() - d.firstIndex) return false;
        for (const std::uint32_t i : l.indices) if (i >= l.vertices.size()) return false;
        for (const PlantVertex& v : l.vertices) if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) return false;
    }
    for (const Float3& tip : p.tips) if (!finite3(tip)) return false;
    return true;
}

} // namespace

void set_plant_store(PlantStore to) { const std::scoped_lock lock(storeMutex); store = std::move(to); }

std::string plant_store_name(const PlantSpec& spec, std::size_t mostTriangles) {
    std::uint64_t a = 0x1234567890ABCDEFULL, b = 0xFEDCBA0987654321ULL;
    const auto add = [&](const void* data, std::size_t size) { a = mix(a, data, size); b = mix(b ^ size, data, size); };
    const auto text = [&](const std::string& t) { const std::uint64_t n = t.size(); add(&n, sizeof n); add(t.data(), t.size()); };
    text(kPlantGrowers); add(&kVersion, sizeof kVersion); text(spec.species); add(&spec.seed, sizeof spec.seed); add(&spec.heightMeters, sizeof spec.heightMeters); add(&spec.quality, sizeof spec.quality); const std::uint64_t most = mostTriangles; add(&most, sizeof most);
    for (const auto& [key, value] : spec.settings) { text(key); text(value); }
    std::string name; for (const char c : spec.species) if (std::isalnum(static_cast<unsigned char>(c)) != 0) name.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c)))); else if (!name.empty() && name.back() != '-') name.push_back('-');
    constexpr char digits[] = "0123456789abcdef"; name.push_back('-'); for (const std::uint64_t h : {a, b}) for (int i = 60; i >= 0; i -= 4) name.push_back(digits[(h >> i) & 15U]);
    return name + ".dveplant";
}

std::vector<std::byte> write_plant(const PlantAsset& plant) {
    if (plant.crystals || plant.gem || plant.light || !plant.drips.empty()) return {}; // these are more than numbers
    for (const PlantMaterial& m : plant.materials) if (m.gathered) return {};
    Writer w; std::uint32_t magic = kMagic, version = kVersion; w(magic); w(version); std::uint64_t sum = 0U; w(sum);
    take(w, const_cast<PlantAsset&>(plant)); // a writer only reads
    sum = mix(1U, w.out.data() + 16U, w.out.size() - 16U); std::memcpy(w.out.data() + 8U, &sum, 8U);
    return std::move(w.out);
}

bool read_plant(std::span<const std::byte> bytes, PlantAsset& out) {
    Reader r{bytes, true}; std::uint32_t magic = 0U, version = 0U; std::uint64_t sum = 0U; r(magic); r(version); r(sum);
    if (!r.good || magic != kMagic || version != kVersion || sum != mix(1U, r.in.data(), r.in.size())) return false;
    PlantAsset plant; take(r, plant); if (!r.good || !r.in.empty() || !sound(plant)) return false;
    out = std::move(plant); return true;
}

bool grow_or_fetch_plant(const PlantSpec& spec, PlantAsset& out, std::string* error, std::size_t mostTriangles) {
    PlantStore now; { const std::scoped_lock lock(storeMutex); now = store; }
    if (!now.read && now.folder.empty()) { if (!grow_plant(spec, out, error)) return false; limit_plant(out, mostTriangles); return true; }
    const std::string name = plant_store_name(spec, mostTriangles);
    if (now.read) if (const auto bytes = now.read(name); bytes && read_plant(*bytes, out)) return true;
    if (!now.folder.empty()) {
        std::error_code problem; const auto path = now.folder / name;
        if (std::filesystem::is_regular_file(path, problem)) {
            std::ifstream file(path, std::ios::binary | std::ios::ate); const std::streamoff size = file ? static_cast<std::streamoff>(file.tellg()) : -1;
            if (size > 0) { std::vector<std::byte> bytes(static_cast<std::size_t>(size)); file.seekg(0); if (file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())) && read_plant(bytes, out)) return true; }
        }
    }
    if (!grow_plant(spec, out, error)) return false;
    limit_plant(out, mostTriangles);
    if (!now.folder.empty()) if (const auto bytes = write_plant(out); !bytes.empty()) {
        // Written beside and moved into place: another program may grow the same plant. A full disk only costs the time next time
        std::error_code problem; std::filesystem::create_directories(now.folder, problem); const auto part = now.folder / (name + "." + std::to_string(std::random_device{}()) + ".part");
        bool written = false; { std::ofstream file(part, std::ios::binary); file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())); file.close(); written = !file.fail(); }
        if (written) std::filesystem::rename(part, now.folder / name, problem);
        if (!written || problem) std::filesystem::remove(part, problem);
    }
    return true;
}

} // namespace dve::vegetation
