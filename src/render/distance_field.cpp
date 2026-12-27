#include "dve/render/distance_field.hpp"

#include <algorithm>
#include <cmath>
#include <future>
#include <limits>

namespace dve::render {
namespace {

// Squared distance along one line to the nearest zero, by the lower envelope of parabolas (Felzenszwalb and Huttenlocher)
void transform_line(float* line, std::size_t stride, int n, std::vector<float>& f, std::vector<int>& v, std::vector<float>& z) {
    constexpr float far = 1.0e12F;
    int k = -1;
    for (int q = 0; q < n; ++q) f[static_cast<std::size_t>(q)] = line[static_cast<std::size_t>(q) * stride];
    for (int q = 0; q < n; ++q) {
        const float value = f[static_cast<std::size_t>(q)]; if (value >= far) continue;
        float from = -far;
        while (k >= 0) {
            const int p = v[static_cast<std::size_t>(k)];
            from = ((value + static_cast<float>(q * q)) - (f[static_cast<std::size_t>(p)] + static_cast<float>(p * p))) / static_cast<float>(2 * (q - p));
            if (from > z[static_cast<std::size_t>(k)]) break;
            --k; from = -far;
        }
        ++k; v[static_cast<std::size_t>(k)] = q; z[static_cast<std::size_t>(k)] = from;
    }
    if (k < 0) return;
    for (int q = 0, i = 0; q < n; ++q) {
        while (i < k && z[static_cast<std::size_t>(i + 1)] < static_cast<float>(q)) ++i;
        const int p = v[static_cast<std::size_t>(i)];
        line[static_cast<std::size_t>(q) * stride] = static_cast<float>((q - p) * (q - p)) + f[static_cast<std::size_t>(p)];
    }
}

std::uint32_t signed_byte(float v) noexcept { return static_cast<std::uint32_t>(static_cast<std::uint8_t>(static_cast<std::int8_t>(std::clamp(v, -1.0F, 1.0F) * 127.0F))); }
std::uint32_t pack_normal(Float3 n) noexcept { return signed_byte(n.x) | signed_byte(n.y) << 8U | signed_byte(n.z) << 16U; }
float byte_of(std::uint32_t v, int i) noexcept { return static_cast<float>((v >> (8 * i)) & 0xFFU) / 255.0F; }
Float3 unpack_normal(std::uint32_t v) noexcept { const auto one = [&](int i) { return static_cast<float>(static_cast<std::int8_t>(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFFU))) / 127.0F; }; return {one(0), one(1), one(2)}; }
struct Cover { float normal[3]{}, color[3]{}, thin{}; };

void build_level(std::span<const DistanceFieldItem> items, const DistanceFieldSettings& s, std::uint32_t level, const DistanceField::Level& place, std::uint8_t* out, std::uint32_t* paint, std::uint32_t* facing) {
    const std::size_t n = s.size, cells = n * n * n; const float cell = place.cell, wide = cell * static_cast<float>(n), per = 1.0F / cell;
    std::vector<float> grid(cells, 0.0F); std::vector<Cover> covers(s.surface ? cells : 0U);
    for (const DistanceFieldItem& item : items) {
        const auto* points = item.points[level]; if (points == nullptr || points->empty()) continue;
        if (item.radius < 2.0F * cell) continue;   // grass would only raise the ground
        if (item.middle.x + item.radius < place.origin.x || item.middle.y + item.radius < place.origin.y || item.middle.z + item.radius < place.origin.z ||
            item.middle.x - item.radius > place.origin.x + wide || item.middle.y - item.radius > place.origin.y + wide || item.middle.z - item.radius > place.origin.z + wide) continue;
        const auto& m = item.toWorld; const float scale = std::sqrt(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]), larger = scale * scale;
        for (const SurfacePoint& p : *points) {
            const float x = (m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3] - place.origin.x) * per, y = (m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7] - place.origin.y) * per, z = (m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11] - place.origin.z) * per;
            if (!(x >= 0.0F && y >= 0.0F && z >= 0.0F)) continue;
            const auto ix = static_cast<std::size_t>(x), iy = static_cast<std::size_t>(y), iz = static_cast<std::size_t>(z); if (ix >= n || iy >= n || iz >= n) continue;
            const std::size_t at = (iz * n + iy) * n + ix; const float area = p.area * larger; grid[at] += area;
            if (!covers.empty()) {
                Cover& c = covers[at]; const Float3 q = unpack_normal(p.normal); const float by = area / std::max(scale, 1.0e-6F);
                c.normal[0] += by * (m[0] * q.x + m[1] * q.y + m[2] * q.z); c.normal[1] += by * (m[4] * q.x + m[5] * q.y + m[6] * q.z); c.normal[2] += by * (m[8] * q.x + m[9] * q.y + m[10] * q.z);
                for (int k = 0; k < 3; ++k) { const float v = byte_of(p.color, k); c.color[k] += area * v * v; }
                c.thin += area * byte_of(p.color, 3);
            }
        }
    }
    const float enough = s.solid * cell * cell;
    for (std::size_t i = 0; i < covers.size(); ++i) if (grid[i] >= enough) {
        const Cover& c = covers[i]; const float per_area = 1.0F / grid[i], length = std::sqrt(c.normal[0] * c.normal[0] + c.normal[1] * c.normal[1] + c.normal[2] * c.normal[2]);
        // Surfaces that face every way at once have no one side either
        facing[i] = length > 1.0e-12F ? pack_normal({c.normal[0] / length, c.normal[1] / length, c.normal[2] / length}) : pack_normal({0.0F, 1.0F, 0.0F});
        paint[i] = pack_surface_color({c.color[0] * per_area, c.color[1] * per_area, c.color[2] * per_area}, c.thin * per_area > 0.5F || length * per_area < 0.35F);
    }
    for (float& v : grid) v = v >= enough ? 0.0F : 1.0e12F;
    std::vector<float> f(n), z(n + 1U); std::vector<int> v(n); const int count = static_cast<int>(n);
    for (std::size_t c = 0; c < n; ++c) for (std::size_t b = 0; b < n; ++b) transform_line(grid.data() + (c * n + b) * n, 1U, count, f, v, z);
    for (std::size_t c = 0; c < n; ++c) for (std::size_t a = 0; a < n; ++a) transform_line(grid.data() + c * n * n + a, n, count, f, v, z);
    for (std::size_t b = 0; b < n; ++b) for (std::size_t a = 0; a < n; ++a) transform_line(grid.data() + b * n + a, n * n, count, f, v, z);
    for (std::size_t i = 0; i < cells; ++i) out[i] = static_cast<std::uint8_t>(std::min(std::sqrt(grid[i]), DistanceField::kFarthestCells) * (255.0F / DistanceField::kFarthestCells) + 0.5F);
}

} // namespace

bool DistanceFieldSettings::validate() const noexcept { return size >= 16U && size <= 256U && levels >= 1U && levels <= 8U && cellMeters >= 0.001F && cellMeters <= 100.0F && ratio >= 1.25F && ratio <= 8.0F && solid > 0.0F && solid <= 4.0F; }
float DistanceFieldSettings::cell(std::uint32_t level) const noexcept { return cellMeters * std::pow(ratio, static_cast<float>(level)); }

std::uint32_t pack_surface_color(Float3 c, bool thin) noexcept { const auto one = [](float v) { return static_cast<std::uint32_t>(std::sqrt(std::clamp(v, 0.0F, 1.0F)) * 255.0F + 0.5F); }; return one(c.x) | one(c.y) << 8U | one(c.z) << 16U | (thin ? 0xFF000000U : 0U); }

std::vector<SurfacePoint> strew_surface(std::size_t triangles, const std::function<std::array<Float3, 3>(std::size_t)>& triangle, float spacing, const std::function<std::uint32_t(std::size_t)>& color) {
    std::vector<SurfacePoint> points; float left = 0.0F; const float share = std::max(spacing * spacing, 1.0e-10F);
    for (std::size_t t = 0; t < triangles; ++t) {
        const auto [a, b, c] = triangle(t); const Float3 u{b.x - a.x, b.y - a.y, b.z - a.z}, v{c.x - a.x, c.y - a.y, c.z - a.z};
        const Float3 n{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x}; const float area = 0.5F * std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        if (!(area > 0.0F) || !std::isfinite(area)) continue;
        const std::uint32_t normal = pack_normal({0.5F * n.x / area, 0.5F * n.y / area, 0.5F * n.z / area}), paint = color ? color(t) : pack_surface_color({0.5F, 0.5F, 0.5F});
        if (area <= share) { // many small ones share a point
            left += area; if (left < 0.5F * share && t + 1U < triangles) continue;
            points.push_back({a.x + (u.x + v.x) / 3.0F, a.y + (u.y + v.y) / 3.0F, a.z + (u.z + v.z) / 3.0F, left, normal, paint}); left = 0.0F; continue;
        }
        // Even rows of points in barycentric coordinates
        const float longest = std::sqrt(std::max({u.x * u.x + u.y * u.y + u.z * u.z, v.x * v.x + v.y * v.y + v.z * v.z, (u.x - v.x) * (u.x - v.x) + (u.y - v.y) * (u.y - v.y) + (u.z - v.z) * (u.z - v.z)}));
        const int rows = static_cast<int>(std::clamp(std::ceil(longest / spacing), 1.0F, 2048.0F)); const float each = area / static_cast<float>(rows * rows), step = 1.0F / static_cast<float>(rows);
        for (int i = 0; i < rows; ++i) for (int j = 0; j < rows - i; ++j) for (int half = 0; half < (j < rows - i - 1 ? 2 : 1); ++half) {
            const float off = half == 0 ? 1.0F / 3.0F : 2.0F / 3.0F, s = (static_cast<float>(i) + off) * step, r = (static_cast<float>(j) + off) * step;
            points.push_back({a.x + u.x * s + v.x * r, a.y + u.y * s + v.y * r, a.z + u.z * s + v.z * r, each, normal, paint});
        }
    }
    return points;
}

std::vector<DistanceField::Level> place_distance_field(const DistanceFieldSettings& s, Float3 focus) {
    std::vector<DistanceField::Level> levels(s.levels);
    for (std::uint32_t l = 0; l < s.levels; ++l) {
        const float cell = s.cell(l), step = cell * static_cast<float>(std::max(s.size / 12U, 1U)), half = 0.5F * cell * static_cast<float>(s.size);
        const auto snapped = [&](float v) { return std::floor(v / step + 0.5F) * step - half; };
        levels[l] = {{snapped(focus.x), snapped(focus.y), snapped(focus.z)}, cell};
    }
    return levels;
}

DistanceField build_distance_field(std::span<const DistanceFieldItem> items, const DistanceFieldSettings& settings, Float3 focus) {
    DistanceField field; if (!settings.validate()) return field;
    field.size = settings.size; field.levels = place_distance_field(settings, focus);
    const std::size_t each = static_cast<std::size_t>(settings.size) * settings.size * settings.size; field.distance.resize(each * settings.levels);
    if (settings.surface) { field.paint.resize(field.distance.size()); field.facing.resize(field.distance.size()); }
    const auto part = [&](std::uint32_t l) { build_level(items, settings, l, field.levels[l], field.distance.data() + each * l, settings.surface ? field.paint.data() + each * l : nullptr, settings.surface ? field.facing.data() + each * l : nullptr); };
    std::vector<std::future<void>> work;
    for (std::uint32_t l = 1; l < settings.levels; ++l) work.push_back(std::async(std::launch::async, [&, l] { part(l); }));
    part(0U);
    for (auto& w : work) w.get();
    return field;
}

float DistanceField::at(Float3 p) const noexcept {
    const auto n = static_cast<float>(size);
    for (std::size_t l = 0; l < levels.size(); ++l) {
        const float x = (p.x - levels[l].origin.x) / levels[l].cell - 0.5F, y = (p.y - levels[l].origin.y) / levels[l].cell - 0.5F, z = (p.z - levels[l].origin.z) / levels[l].cell - 0.5F;
        if (!(x >= 0.0F && y >= 0.0F && z >= 0.0F && x < n - 1.0F && y < n - 1.0F && z < n - 1.0F)) continue;
        const auto ix = static_cast<std::size_t>(x), iy = static_cast<std::size_t>(y), iz = static_cast<std::size_t>(z); const float fx = x - static_cast<float>(ix), fy = y - static_cast<float>(iy), fz = z - static_cast<float>(iz);
        const std::uint8_t* grid = distance.data() + l * size * size * size;
        const auto cell = [&](std::size_t i, std::size_t j, std::size_t k) { return static_cast<float>(grid[((iz + k) * size + iy + j) * size + ix + i]); };
        const auto row = [&](std::size_t j, std::size_t k) { return std::lerp(cell(0, j, k), cell(1, j, k), fx); };
        return std::lerp(std::lerp(row(0, 0), row(1, 0), fy), std::lerp(row(0, 1), row(1, 1), fy), fz) * (kFarthestCells / 255.0F) * levels[l].cell;
    }
    return std::numeric_limits<float>::max();
}

DistanceField::Surface DistanceField::first_surface(Float3 from, Float3 d, float reach) const noexcept {
    Surface s; if (levels.empty() || paint.size() != distance.size() || facing.size() != distance.size()) return s;
    const std::size_t n = size; const float limit = static_cast<float>(n); float t = 0.0F;
    for (int i = 0; i < 256 && t < reach; ++i) {
        const Float3 p{from.x + d.x * t, from.y + d.y * t, from.z + d.z * t}; std::size_t l = 0, at = 0;
        for (; l < levels.size(); ++l) {
            const float x = (p.x - levels[l].origin.x) / levels[l].cell, y = (p.y - levels[l].origin.y) / levels[l].cell, z = (p.z - levels[l].origin.z) / levels[l].cell;
            if (x >= 0.0F && y >= 0.0F && z >= 0.0F && x < limit && y < limit && z < limit) { at = ((l * n + static_cast<std::size_t>(z)) * n + static_cast<std::size_t>(y)) * n + static_cast<std::size_t>(x); break; }
        }
        if (l == levels.size()) return s;
        const float cell = levels[l].cell;
        if (distance[at] == 0U) { s.found = true; s.place = p; s.cell = cell; s.normal = unpack_normal(facing[at]); s.thin = (paint[at] >> 24U) != 0U; const auto c = [&](int k) { const float v = byte_of(paint[at], k); return v * v; }; s.color = {c(0), c(1), c(2)}; return s; }
        t += std::max(static_cast<float>(distance[at]) * (kFarthestCells / 255.0F) - 1.75F, 0.4F) * cell; // from the middle of one cell to that of the other: less half a diagonal of each
    }
    return s;
}

float DistanceField::visibility(Float3 from, Float3 d, float reach, float spread) const noexcept {
    if (levels.empty()) return 1.0F;
    float lit = 1.0F, t = 0.0F;
    for (int i = 0; i < 96 && t < reach; ++i) {
        const Float3 p{from.x + d.x * t, from.y + d.y * t, from.z + d.z * t}; const float h = at(p); if (h == std::numeric_limits<float>::max()) break;
        float cell = levels.back().cell;
        for (const Level& l : levels) { const float w = l.cell * static_cast<float>(size), e = 0.5F * l.cell; if (p.x - l.origin.x >= e && p.y - l.origin.y >= e && p.z - l.origin.z >= e && p.x - l.origin.x < w - e && p.y - l.origin.y < w - e && p.z - l.origin.z < w - e) { cell = l.cell; break; } }
        const float clear = h - 0.5F * cell; if (clear <= 0.0F) return 0.0F;
        if (t > 0.0F) lit = std::min(lit, clear / std::max(spread * t, 1.0e-6F));
        t += std::max(clear, 0.35F * cell);
    }
    return std::clamp(lit, 0.0F, 1.0F);
}

} // namespace dve::render
