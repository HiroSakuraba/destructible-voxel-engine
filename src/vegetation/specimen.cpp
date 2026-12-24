// Rock and crystals as one piece. The rock is a solid field; crystals take root on it, the rock swells round their feet,
// a crust of small crystals spreads from them, and rust, dirt and shade follow from where they stand.
#include "specimen.hpp"

#include "cutting.hpp"
#include "open_light.hpp"
#include "dve/geology/shape_builders.hpp"

namespace dve::vegetation {
namespace {
struct Kind {
    const char* name; char form; int mineral;                 // g hollow, s seam, c on top, p patch
    float large, mid, small, slim;                            // half widths as shares of the rock's radius; length / width
    float cover, scattered, rust, crumbly, holes, rind;
    const char* quartz; float stain, clarity;
    std::uint32_t rock, rock2, rusty, crust;
};
constexpr Kind K[] = {
    //            form min large  mid    small  slim  cover scat  rust  crumb holes rind  quartz  stain clear
    {"seam",      's', 0, .150F, .085F, .036F, 4.0F, 1.0F, .60F, .30F, .45F, .00F, .22F, "milky", .40F, .30F, 0x7A4238, 0x96604F, 0x86432C, 0xB48F82},
    {"geode",     'g', 0, .070F, .042F, .020F, 8.5F, 1.0F, .10F, .60F, .75F, .10F, .60F, "clear", .35F, .72F, 0xA88C66, 0x8E8672, 0x9A7040, 0xD2B88E},
    {"dogtooth",  'g', 1, .130F, .080F, .036F, 4.4F, 1.0F, .05F, .50F, .90F, .05F, .55F, "clear", .20F, .50F, 0x9C6A50, 0x84503E, 0x8A4A30, 0xD8CEBC},
    {"needles",   'g', 3, .017F, .012F, .008F, 24.F, 1.0F, .12F, .30F, .55F, .60F, .60F, "clear", .00F, .60F, 0x6E665E, 0x7E7464, 0xA08848, 0xD2D2CE},
    {"cluster",   'c', 0, .170F, .085F, .034F, 8.0F, 1.0F, .10F, .30F, .85F, .15F, .60F, "clear", .12F, .85F, 0xC4AC8C, 0xAC9478, 0xA8702E, 0xE0D6C8},
    {"scattered", 'p', 0, .085F, .050F, .024F, 5.6F, .55F, .80F, .60F, .70F, .20F, .12F, "clear", .15F, .70F, 0x5C4A3A, 0x40372E, 0x80563A, 0xB09C82},
};
geo::Vec3 v(Float3 p) { return {p.x, p.y, p.z}; }
Float3 f(geo::Vec3 p) { return {p.x, p.y, p.z}; }
float blend(float a, float b, float k) { const float h = std::max(k - std::abs(a - b), 0.0F) / k; return std::min(a, b) - 0.25F * k * h * h; }
struct Lump { float first{9}, second{9}, code{}, rise{}; };
Lump lumps(Float3 p, std::uint32_t salt) { // cells in space; `rise`: each is a facet that tilts its own way
    const int cx = floor_int(p.x), cy = floor_int(p.y), cz = floor_int(p.z); Lump c;
    for (int k = cz - 1; k <= cz + 1; ++k) for (int j = cy - 1; j <= cy + 1; ++j) for (int i = cx - 1; i <= cx + 1; ++i) {
        const std::uint32_t h = mix_bits(static_cast<std::uint32_t>(i) * 73856093U ^ static_cast<std::uint32_t>(j) * 19349663U ^ static_cast<std::uint32_t>(k) * 83492791U ^ salt * 2654435761U); const Float3 d{p.x - static_cast<float>(i) - chance(h), p.y - static_cast<float>(j) - chance(h + 1U), p.z - static_cast<float>(k) - chance(h + 2U)}; const float l = length3(d);
        if (l < c.first) { c.second = c.first; c.first = l; c.code = chance(h + 3U); c.rise = d.x * (chance(h + 4U) - 0.5F) + d.y * (chance(h + 5U) - 0.5F) + d.z * (chance(h + 6U) - 0.5F); } else c.second = std::min(c.second, l);
    }
    return c;
}
} // namespace

std::vector<std::string> specimen_names() { std::vector<std::string> out; for (const Kind& k : K) out.emplace_back(k.name); return out; }

float Specimen::hollow(Float3 p) const noexcept {
    const float s = d_.open; if (s <= 0.0F || form_ == 'c') return 9.0F; const Float3 q = p * (1.0F / R_); const float lump = 0.30F * (clouds3(q * 1.9F, salt_ + 11U) - 0.45F) + 0.10F * (noise3(q * 6.0F, salt_ + 13U) - 0.5F);
    if (form_ == 's') { const float y = q.y - 0.62F - 0.16F * q.x + 0.22F * (noise3({q.x * 1.3F, 4.0F, q.z}, salt_ + 15U) - 0.5F), back = 0.35F - q.z - 0.35F * q.x; return R_ * std::max(std::abs(y) - s * (0.14F + 0.45F * lump + 0.10F * std::max(q.z, 0.0F)), back - 0.75F * s); }
    if (form_ == 'p') { const Float3 c{q.x, q.y - 0.72F, q.z - 1.02F}; return R_ * (std::sqrt(c.x * c.x / 0.72F + c.y * c.y / 0.34F + c.z * c.z / 0.16F) - s) * 0.45F + R_ * lump * 0.6F; }
    const float a = q.y - 0.66F - 0.12F * std::sin(2.6F * q.x + 1.0F), k1 = std::sqrt(q.x * q.x / 0.50F + a * a / 0.105F + (q.z - 0.75F) * (q.z - 0.75F) / 0.62F), x2 = q.x + 0.55F, k2 = std::sqrt(x2 * x2 / 0.12F + (q.y - 0.48F) * (q.y - 0.48F) / 0.07F + (q.z - 0.62F) * (q.z - 0.62F) / 0.20F);
    return R_ * (0.34F * (blend(k1, k2, 0.25F) - s) + 0.75F * lump);
}
float Specimen::body(Float3 p) const noexcept {
    const Float3 q = p * (1.0F / R_); float d = -9.0F; for (const auto& b : broken_) d = blend(-d, -(q.x * b[0] + (q.y - 0.62F) * b[1] + q.z * b[2] - b[3]), 0.03F) * -1.0F;
    if (std::abs(d) > 0.34F) return std::max(R_ * (d > 0.0F ? d - 0.2F : d + 0.2F) * 0.8F, d > 0.0F ? -9.0F : -hollow(p)); // too far from the outside for the details to matter
    const float c = d_.crumbly, big = clouds3(q * 2.1F, salt_ + 21U) - 0.45F; const Lump a = lumps(q * 5.5F, salt_ + 23U), e = lumps(q * 15.0F, salt_ + 25U); d += 0.16F * big + 0.12F * a.rise + 0.034F * e.rise * (0.5F + c) + 0.035F * c * (clouds3(q * 13.0F, salt_ + 27U) - 0.5F) * 1.6F + 0.012F * c * (noise3(q * 34.0F, salt_ + 29U) - 0.5F);
    if (d_.holes > 0.0F) { const Lump h = lumps(Float3{q.x * 6.0F, q.y * 8.5F, q.z * 6.0F}, salt_ + 31U); if (h.code < 0.55F * d_.holes) d = std::max(d, (0.36F * (0.4F + h.code) - h.first) / 8.0F); }
    return std::max(R_ * d * 0.8F, -hollow(p));
}
float Specimen::read(const std::vector<float>& of, const Grid& g, Float3 p) noexcept {
    const float x = std::clamp((p.x - g.low.x) / g.h, 0.0F, static_cast<float>(g.nx) - 1.001F), y = std::clamp((p.y - g.low.y) / g.h, 0.0F, static_cast<float>(g.ny) - 1.001F), z = std::clamp((p.z - g.low.z) / g.h, 0.0F, static_cast<float>(g.nz) - 1.001F); const int i = static_cast<int>(x), j = static_cast<int>(y), k = static_cast<int>(z); const float a = x - static_cast<float>(i), b = y - static_cast<float>(j), c = z - static_cast<float>(k);
    const auto at = [&](int l, int m, int n) { return of[g.id(i + l, j + m, k + n)]; }; const auto row = [&](int m, int n) { return std::lerp(at(0, m, n), at(1, m, n), a); }; return std::lerp(std::lerp(row(0, 0), row(1, 0), b), std::lerp(row(0, 1), row(1, 1), b), c);
}
float Specimen::foot(Float3 p) const noexcept { return near_.empty() ? 9.0F : read(near_, nearGrid_, p); }
void Specimen::grow_rock() {
    // How far the nearest foot is, and how wide it is
    const auto box = [&](float h) { Grid g; g.h = h; g.low = {-1.34F * R_, -0.05F * R_, -1.12F * R_}; g.nx = static_cast<int>(2.68F * R_ / h) + 2; g.ny = static_cast<int>(1.55F * R_ / h) + 2; g.nz = static_cast<int>(2.24F * R_ / h) + 2; return g; };
    const float reach = 0.16F * R_; std::vector<float> wide; if (!feet_.empty()) {
        nearGrid_ = box(R_ * (film_ ? 0.014F : 0.018F)); const Grid& g = nearGrid_; near_.assign(g.size(), reach); wide.assign(g.size(), 0.0F);
        geo::build_detail::for_slices(6, 6U, [&](int part) { const int from = g.nz * part / 6, to = g.nz * (part + 1) / 6; for (const Foot& o : feet_) {
            const float e = reach + o.w + 0.1F * o.l; const auto lo = [&](float x, float b) { return static_cast<int>((x - e - b) / g.h); }; const auto hi = [&](float x, float b) { return static_cast<int>((x + e - b) / g.h) + 1; };
            for (int z = std::max(from, lo(o.at.z, g.low.z)); z < std::min(to, hi(o.at.z, g.low.z)); ++z) for (int y = std::max(0, lo(o.at.y, g.low.y)); y < std::min(g.ny, hi(o.at.y, g.low.y)); ++y) for (int x = std::max(0, lo(o.at.x, g.low.x)); x < std::min(g.nx, hi(o.at.x, g.low.x)); ++x) {
                const Float3 d = g.at(x, y, z) - o.at; const float t = std::clamp(dot3(d, o.axis), -0.2F * o.l, 0.0F), far = length3(d - o.axis * t) - 0.58F * o.w; const std::size_t i = g.id(x, y, z); if (far < near_[i]) { near_[i] = far; wide[i] = o.w; }
            }
        } });
    }
    rockGrid_ = box(R_ * (film_ ? 0.0085F : 0.018F)); const Grid& g = rockGrid_; rock_.resize(g.size());
    geo::build_detail::sample_lattice(rock_, g.nx, g.ny, g.nz, g.h, true, 6U, [&](geo::Vec3 q) {
        const Float3 p = f(q); const float d = body(p); if (near_.empty() || std::abs(d) > 0.12F * R_) return d; const float t = read(near_, nearGrid_, p); if (t > 0.98F * reach) return d; const float w = read(wide, nearGrid_, p);
        return blend(d, t + 0.12F * w, std::min(0.75F * w, 0.08F * R_) * d_.collar + 1.0e-4F); // a fillet round each foot
    }, [&](int x, int y, int z) { return v(g.at(x, y, z)); });
}
float Specimen::crust(Float3 p) const noexcept {
    if (d_.rind <= 0.0F) return 9.0F; const Float3 q = p * (1.0F / R_); return foot(p) - R_ * d_.rind * (0.075F * clouds3(q * 5.0F, salt_ + 41U) * 1.6F - 0.012F + 0.02F * (noise3(q * 22.0F, salt_ + 43U) - 0.5F));
}

bool Specimen::grow(const std::string& name, std::map<std::string, std::string>& settings, bool film, std::uint32_t seed, std::string* error) {
    const auto it = std::find_if(std::begin(K), std::end(K), [&](const Kind& k) { return name == k.name; });
    if (it == std::end(K)) { std::string known; for (const Kind& k : K) known += std::string(known.empty() ? "" : ", ") + k.name; set_error(error, "no specimen is called '" + name + "'; there are " + known); return false; }
    const Kind& k = *it; Dials& d = d_; film_ = film; form_ = k.form; mineral_ = k.mineral; salt_ = (seed * 977U + 31U) & 0xFFFFFU; for (const char c : name) salt_ = (salt_ * 31U + static_cast<std::uint32_t>(c)) & 0xFFFFFU;
    d.rust = k.rust; d.crumbly = k.crumbly; d.holes = k.holes; d.rind = k.rind; d.scattered = k.scattered; d.rock = hex(k.rock); d.rock2 = hex(k.rock2); d.rusty = hex(k.rusty); d.crust = hex(k.crust); settings.try_emplace("quartz", k.quartz); settings.try_emplace("clarity", std::to_string(k.clarity)); look_.stain = k.stain; look_.damage = 0.35F; look_.crystals = k.cover;
    if (!take_number(settings, "size", d.size, 0.03F, 3, error) || !take_number(settings, "open", d.open, 0, 1.6F, error) || !take_number(settings, "rust", d.rust, 0, 1, error) || !take_number(settings, "dirt", d.dirt, 0, 1, error) || !take_number(settings, "crumbly", d.crumbly, 0, 1, error) || !take_number(settings, "holes", d.holes, 0, 1, error) ||
        !take_number(settings, "collar", d.collar, 0, 3, error) || !take_number(settings, "rind", d.rind, 0, 4, error) || !take_number(settings, "scattered", d.scattered, 0, 2, error) || !take_color(settings, "rock_color", d.rock, error) || !take_color(settings, "rock_color2", d.rock2, error) || !take_color(settings, "rust_color", d.rusty, error) || !take_color(settings, "crust_color", d.crust, error) || !take_pocket(settings, look_, error)) return false;
    d.crystals = look_.crystals; d.crystalSize = look_.crystalSize; R_ = 0.5F * d.size; Rolls r{salt_ + 1U};
    for (int i = 0; i < 18; ++i) { const float y = 1.0F - 2.0F * (static_cast<float>(i) + 0.5F) / 18.0F, a = 2.3999632F * static_cast<float>(i) + r(-0.5F, 0.5F), w = std::sqrt(1.0F - y * y); const Float3 n = unit3({w * std::cos(a), y, w * std::sin(a)}); broken_.push_back({n.x, n.y, n.z, std::sqrt(1.30F * n.x * n.x + 0.42F * n.y * n.y + 0.72F * n.z * n.z) * r(0.88F, 1.02F)}); }
    broken_.push_back({0.0F, -1.0F, 0.0F, 0.60F}); plant(); return true;
}

void Specimen::plant() {
    geo::ProceduralShape shape; const float far = 1.55F * R_; shape.min = {-far, -0.06F * R_, -far}; shape.max = {far, 1.9F * R_, far}; shape.distance = [this](geo::Vec3 p) { return body(f(p)); }; shape.look = [](geo::Vec3, geo::Vec3) { return geo::SurfaceLook{}; }; shape.steady = true;
    const geo::PolygonMesh mesh = geo::build_polygons(shape, 0.035F * R_, 5U); struct Spot { Float3 at, in; float want; }; std::vector<Spot> spots; std::vector<float> sums; float sum = 0.0F; Rolls r{salt_ + 51U};
    // Where crystals like to grow: on the walls of the hollow, over its lip, and here and there outside
    for (std::size_t i = 0; i + 2U < mesh.triangles.size(); i += 3U) {
        const Float3 a = f(mesh.positions[mesh.triangles[i]]), b = f(mesh.positions[mesh.triangles[i + 1U]]), c = f(mesh.positions[mesh.triangles[i + 2U]]), p = (a + b + c) * (1.0F / 3.0F); Float3 n = f(mesh.normals[mesh.triangles[i]]) + f(mesh.normals[mesh.triangles[i + 1U]]) + f(mesh.normals[mesh.triangles[i + 2U]]); n = unit3(n);
        if (p.y < 0.10F * R_) continue; const Float3 q = p * (1.0F / R_); const float h = hollow(p) / R_, patch = clouds3(q * 2.6F, salt_ + 53U), rough = 0.08F * (clouds3(q * 5.0F, salt_ + 55U) - 0.5F); float want = 0.0F;
        if (form_ == 'c') want = soft(0.30F, 0.55F, n.y + 0.4F * (patch - 0.5F)) * soft(0.95F, 0.55F, std::sqrt(q.x * q.x + q.z * q.z) + 4.0F * rough); else want = soft(0.09F, 0.02F, h + rough);
        if (form_ == 's') want = std::max(want, 0.9F * soft(0.42F, 0.24F, h + 3.0F * rough) * soft(0.0F, 0.5F, n.z + 0.6F * (0.4F - n.y))); // the seam's lips hang full as well
        want = std::max(want, soft(1.02F - 0.36F * std::min(d_.scattered, 1.5F), 1.10F - 0.36F * std::min(d_.scattered, 1.5F), patch + 0.35F * soft(0.7F, 0.1F, h)) * (form_ == 'c' ? 0.5F : 0.8F)); if (want <= 0.02F) continue;
        sum += 0.5F * length3(cross3(b - a, c - a)) * want; sums.push_back(sum); spots.push_back({p, n, want});
    }
    if (spots.empty()) { grow_rock(); return; } Crowd taken; const float s = d_.crystalSize * R_; const Kind& k = *std::find_if(std::begin(K), std::end(K), [&](const Kind& x) { return x.form == form_ && x.mineral == mineral_; });
    const auto grow = [&](int count, float small, float large, float share, float bend, int kind) {
        int misses = 0; for (int i = 0; i < count && misses < 420;) {
            ++misses; const Spot& at = spots[std::min<std::size_t>(static_cast<std::size_t>(std::lower_bound(sums.begin(), sums.end(), r() * sum) - sums.begin()), spots.size() - 1U)]; const float w = s * small * std::pow(large / small, std::pow(r(), 1.4F)) * std::lerp(0.6F, 1.0F, at.want); if (!taken.room(at.at, w, share)) continue;
            const float l = kind == 2 ? 2.0F * w : w * k.slim * r(0.72F, 1.25F); Float3 lean = at.in + Float3{r(-1, 1), r(-1, 1), r(-1, 1)} * bend; if (form_ == 'c') lean = lean + Float3{0.35F * at.at.x / R_, 0.9F, 0.25F * at.at.z / R_}; if (form_ == 'p') lean = lean + Float3{r(-1, 1), r(-1, 1), 0.2F} * 0.8F;
            const Float3 axis = unit3(lean); if (dot3(axis, at.in) < (form_ == 'p' ? 0.05F : 0.35F)) continue; const float sunk = kind == 2 ? 0.35F : r(0.22F, 0.36F); // of its length lies in the rock
            const Float3 tip = at.at + axis * (l * (1.0F - sunk)); if (body(tip) < 0.2F * w || body(at.at + axis * (0.45F * l)) < 0.3F * w) continue;
            const int fan = kind == 3 ? 7 : 1; for (int n = 0; n < fan; ++n) { Prism p; p.kind = kind; p.w = w * (n == 0 ? 1.0F : r(0.6F, 1.0F)); p.l = 0.5F * l * (n == 0 ? 1.0F : r(0.6F, 1.05F)); p.axis = n == 0 ? axis : unit3(axis + Float3{r(-1, 1), r(-1, 1), r(-1, 1)} * 0.40F); p.at = at.at + p.axis * (p.l * (1.0F - 2.0F * sunk)); p.code = static_cast<std::uint32_t>(r() * 4.0e9F); prisms_.push_back(p); feet_.push_back({at.at, p.axis, p.w, 2.0F * p.l}); }
            taken.add(at.at, w * (kind == 3 ? 2.2F : 1.0F)); ++i; misses = 0;
        }
    };
    const float c = d_.crystals; const auto n = [&](float x) { return static_cast<int>(x * c + 0.5F); };
    if (c > 0.0F) {
        grow(n(form_ == 'c' ? 5.0F : 16.0F), 0.75F * k.large, 1.25F * k.large, 0.95F, 0.28F, mineral_); if (form_ == 's') grow(n(26.0F), 0.030F, 0.060F, 0.70F, 0.5F, 2);
        grow(n(110.0F), 0.75F * k.mid, 1.3F * k.mid, 0.74F, 0.32F, mineral_); if (form_ == 's') grow(n(70.0F), 0.018F, 0.036F, 0.70F, 0.5F, 2); grow(n(form_ == 'p' ? 260.0F : 1900.0F), 0.6F * k.small, 1.4F * k.small, 0.68F, 0.36F, mineral_);
    }
    grow_rock();
}

Float3 Specimen::inside(Float3 p) const { const Float3 q = p * (1.0F / R_); if (crust(p) < 0.0F) return d_.crust * (0.8F + 0.3F * noise3(q * 30.0F, salt_)); return mix(d_.rock, d_.rock2, soft(0.35F, 0.65F, clouds3(q * 3.0F, salt_ + 61U))) * (0.8F + 0.4F * noise3(q * 24.0F, salt_ + 63U)); }

void Specimen::build(Builder& b, int level) const {
    const float h = rockGrid_.h * static_cast<float>(1 << (level + (level > 1 ? 1 : 0))); const Grid& fine_ = rockGrid_; const auto solid = [this](Float3 p) { return read(rock_, rockGrid_, p); };
    geo::ProceduralShape shape; shape.min = v(fine_.at(1, 1, 1)); shape.max = v(fine_.at(fine_.nx - 2, fine_.ny - 2, fine_.nz - 2)); shape.distance = [&](geo::Vec3 p) { return solid(f(p)); }; shape.look = [](geo::Vec3, geo::Vec3) { return geo::SurfaceLook{}; }; shape.steady = level < 2;
    const geo::PolygonMesh mesh = geo::build_polygons(shape, h, 6U); if (mesh.triangles.empty()) return;
    // Rock and crystals in a coarse grid, for the light that reaches each point
    const float far = 1.55F * R_; OpenLight open({-far, -0.1F * R_, -far}, {far, 2.2F * R_, far}, 0.03F * R_);
    open.fill([&](Float3 p) { return p.x > shape.min.x && p.x < shape.max.x && p.y > shape.min.y && p.y < shape.max.y && p.z > shape.min.z && p.z < shape.max.z && solid(p) < 0.0F; });
    for (const Prism& p : prisms_) open.rod(p.at, p.axis, p.l, p.w, 1U); const auto light = [&](Float3 p, Float3 n) { return open.at(p, n); };
    std::vector<Corner> points(mesh.positions.size()); { std::atomic<std::size_t> next{0}; const auto work = [&] { for (std::size_t from = next.fetch_add(512U); from < points.size(); from = next.fetch_add(512U)) for (std::size_t i = from; i < std::min(from + 512U, points.size()); ++i) {
        Corner& c = points[i]; c.p = f(mesh.positions[i]); c.n = f(mesh.normals[i]); { const float e = 0.7F * fine_.h; const Float3 n{solid(c.p + Float3{e, 0, 0}) - solid(c.p - Float3{e, 0, 0}), solid(c.p + Float3{0, e, 0}) - solid(c.p - Float3{0, e, 0}), solid(c.p + Float3{0, 0, e}) - solid(c.p - Float3{0, 0, e})}; if (length3(n) > 1.0e-7F) c.n = unit3(n); } c.l = light(c.p, c.n); const Float3 q = c.p * (1.0F / R_); const float cloud = clouds3(q * 3.0F, salt_ + 61U), fine = clouds3(q * 11.0F, salt_ + 65U), grain = noise3(q * 34.0F, salt_ + 67U), wall = soft(0.06F, 0.0F, hollow(c.p) / R_), near = soft(0.16F, 0.01F, foot(c.p) / R_);
        Float3 k = mix(d_.rock, d_.rock2, soft(0.35F, 0.65F, cloud + 0.3F * (fine - 0.5F))) * (0.74F + 0.30F * fine + 0.22F * grain); const float iron = soft(0.62F - 0.35F * d_.rust, 0.86F - 0.35F * d_.rust, clouds3(q * 2.3F, salt_ + 69U) + 0.30F * (fine - 0.5F) + 0.16F * near + 0.10F * wall) * d_.rust * 1.3F; k = mix(k, d_.rusty * (0.55F + 0.75F * fine), std::min(iron, 0.85F));
        k = mix(k, d_.rusty * 0.30F, 0.7F * d_.rust * soft(0.62F, 0.75F, clouds3(q * 7.0F, salt_ + 71U))); k = mix(k, hex(0xA88C66) * (0.8F + 0.4F * grain), 0.6F * d_.dirt * soft(0.35F, 0.9F, c.n.y) * soft(0.35F, 0.6F, fine)); c.c = k;
    } }; std::vector<std::jthread> team; for (int i = 0; i < 5; ++i) team.emplace_back(work); work(); }
    std::vector<Gather> stone, sugar; for (int i = 0; i < 3; ++i) { stone.push_back({b.parts[0], {}}); sugar.push_back({b.parts[1], {}}); } const float tile = 0.8F * R_;
    for (std::size_t i = 0; i + 2U < mesh.triangles.size(); i += 3U) {
        Three t{points[mesh.triangles[i]], points[mesh.triangles[i + 1U]], points[mesh.triangles[i + 2U]]}; const Float3 n = cross3(t[1].p - t[0].p, t[2].p - t[0].p), a{std::abs(n.x), std::abs(n.y), std::abs(n.z)}; const std::size_t way = a.x > a.y && a.x > a.z ? 0U : a.y > a.z ? 1U : 2U; for (Corner& c : t) { c.u = (way == 0U ? c.p.z : c.p.x) / tile; c.v = (way == 1U ? c.p.z : c.p.y) / tile; } // maps are laid on from the side that a triangle faces
        split_by(t, [this](Float3 p) { return crust(p); }, 0.75F * h, true, [&](Three k, bool pale) {
            if (!pale) { stone[way].add(k, 2.0F); return; }
            for (Corner& c : k) { const Float3 q = c.p * (1.0F / R_); const float in = soft(0.0F, -0.05F * R_, crust(c.p)), fine = clouds3(q * 14.0F, salt_ + 73U); Float3 e = d_.crust * (0.68F + 0.35F * fine); e = mix(e, d_.rusty * (0.7F + 0.5F * fine), std::min(0.9F, look_.stain * (0.35F + 0.9F * (1.0F - in)) * soft(0.38F, 0.62F, clouds3(q * 4.5F, salt_ + 75U)))); c.c = e; } sugar[way].add(k, 2.0F);
        });
    }
}

std::vector<PlantMaterial> Specimen::materials(std::uint32_t size) const {
    std::vector<PlantMaterial> out; const float T = 0.8F * R_; const std::uint32_t s = salt_ + 301U; const float c = d_.crumbly;
    { // Rock: grains, crumbs and pits
        PlantMaterial m = paint_material(size, 0.02F * R_, [&](float u, float v2) {
            SurfaceTexel t; const float a = tile_clouds(u, v2, 5, 5, s), f1 = tile_clouds(u, v2, 18, 18, s + 3U), dot = tile_noise(u * 300.0F, v2 * 300.0F, 300, 300, s + 6U); const Cells g = tile_cells(u * 70.0F + 1.2F * (f1 - 0.5F), v2 * 70.0F, 70, 70, s + 8U, 0.95F), k = tile_cells(u * 24.0F + (f1 - 0.5F), v2 * 24.0F + (a - 0.5F), 24, 24, s + 11U, 0.95F);
            const float pit = k.code < 0.22F ? soft(0.40F, 0.10F, k.first) : 0.0F, crumb = soft(0.7F, 0.1F, g.first); float bright = 0.50F * (0.78F + 0.30F * (g.code - 0.5F) + 0.50F * (f1 - 0.5F) + 0.22F * (a - 0.5F) + 0.18F * (dot - 0.5F) + 0.16F * crumb); bright *= 1.0F - 0.55F * pit; bright = std::max(bright, 0.04F) * 1.25F; const float warm = 0.5F * (g.code - 0.5F) * (0.5F + d_.rust);
            t.color = {bright * (1.0F + 0.30F * warm), bright, bright * (1.0F - 0.45F * warm)}; t.height = R_ * (0.010F * f1 + (0.004F + 0.006F * c) * crumb + 0.0015F * dot - 0.014F * pit); t.roughness = g.code > 0.93F ? 0.35F : 0.88F; return t;
        }, T, T); m.leaf = false; m.wax = 0.0F; out.push_back(std::move(m));
    }
    { // Crust: sugar of tiny crystals, each face shining its own way
        PlantMaterial m = paint_material(size, 0.015F * R_, [&](float u, float v2) {
            SurfaceTexel t; const float a = tile_clouds(u, v2, 9, 9, s + 21U); const auto face = [&](int n, std::uint32_t q) { const Cells k = tile_cells(u * static_cast<float>(n) + 0.8F * (a - 0.5F), v2 * static_cast<float>(n), n, n, q, 0.95F); const float turn = k.code * kTurn; return std::array<float, 3>{k.code, 0.6F - k.first + 0.35F * k.first * std::cos(6.0F * std::floor(6.0F * std::atan2(k.second - k.first, k.first) + turn)), soft(0.10F, 0.0F, k.second - k.first)}; };
            const auto big = face(38, s + 23U), small = face(96, s + 27U); const bool large = big[0] > 0.45F; const auto& k = large ? big : small; const float bright = 0.5F * (0.82F + 0.30F * (k[0] - 0.5F) + 0.35F * (a - 0.5F)) * (1.0F - 0.45F * k[2]) * 1.15F; t.color = {bright, bright, bright}; t.height = R_ * ((large ? 0.030F : 0.012F) * k[1]); t.roughness = 0.22F + 0.35F * k[0]; return t;
        }, T, T); m.leaf = false; m.wax = 0.25F; m.soak = 0.35F; out.push_back(std::move(m));
    }
    return out;
}
} // namespace dve::vegetation
