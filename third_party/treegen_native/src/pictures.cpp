#include "pictures.hpp"

#include <array>
#include <cmath>

#include "bands.hpp"
#include "maths.hpp"

namespace treegen {

namespace {

const int cutoff = int(std::ceil(255 * 0.43));

using Bytes = std::vector<uint8_t>;

const std::array<float, 256>& linear() {
  static const auto table = [] {
    std::array<float, 256> values;
    for (int i = 0; i < 256; i++) {
      const double x = i / 255.0;
      values[size_t(i)] = float(x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4));
    }
    return values;
  }();
  return table;
}

const std::array<uint8_t, 4097>& srgb() {
  static const auto table = [] {
    std::array<uint8_t, 4097> values;
    for (int i = 0; i <= 4096; i++) {
      const double x = i / 4096.0;
      values[size_t(i)] = uint8_t(rounded(255 * (x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1 / 2.4) - 0.055)));
    }
    return values;
  }();
  return table;
}

// Half as wide. Colours count as much as they can be seen.
Bytes halved(const Bytes& from, int n) {
  Bytes to(size_t(n) * n * 4);
  const size_t stride = size_t(n) * 8;
  for (size_t y = 0, k = 0; y < size_t(n); y++)
    for (size_t x = 0; x < size_t(n); x++, k += 4) {
      const size_t i = y * stride * 2 + x * 8, j = i + stride;
      const int a = from[i + 3], b = from[i + 7], c = from[j + 3], d = from[j + 7], weight = a + b + c + d;
      for (size_t channel = 0; channel < 3; channel++) {
        const size_t u = i + channel, v = j + channel;
        if (!weight) {
          to[k + channel] = uint8_t((from[u] + from[u + 4] + from[v] + from[v + 4] + 2) >> 2);
          continue;
        }
        const double sum = double(linear()[from[u]]) * a + double(linear()[from[u + 4]]) * b +
                           double(linear()[from[v]]) * c + double(linear()[from[v + 4]]) * d;
        to[k + channel] = srgb()[size_t(rounded(sum * 4096 / weight))];
      }
      to[k + 3] = uint8_t((weight + 2) >> 2);
    }
  return to;
}

// Makes one quadrant as full as it was in the large picture.
void preserve(Bytes& texels, int n, int tile, double coverage) {
  const size_t side = size_t(n) / 2, row = size_t(n) * 4;
  const size_t start = (size_t(tile % 2) + size_t(tile / 2) * size_t(n)) * side * 4 + 3;
  std::array<int, 256> histogram{};
  for (size_t y = 0; y < side; y++)
    for (size_t x = 0; x < side; x++) histogram[texels[start + y * row + x * 4]]++;
  const double target = rounded(coverage * double(side) * double(side));
  if (target == 0) return;
  int total = 0, threshold = cutoff;
  for (int i = 255; i > 0; i--) {
    total += histogram[size_t(i)];
    if (total < target) continue;
    // The closer side of a bin that many share.
    threshold = total - target > target - (total - histogram[size_t(i)]) ? i + 1 : i;
    break;
  }
  const double scale = std::min(2.6, double(cutoff) / std::min(cutoff, threshold));
  if (scale == 1) return;
  for (size_t y = 0; y < side; y++)
    for (size_t x = 0; x < side; x++) {
      uint8_t& alpha = texels[start + y * row + x * 4];
      alpha = uint8_t(std::min(255.0, rounded(alpha * scale)));
    }
}

// Once a quadrant is down to a single texel, rounding can erase the whole crown. This lifts the last ones just
// above the cutoff.
void retainCrown(std::vector<Bytes>& levels, const std::array<int, 4>& coverage) {
  Bytes &one = levels[levels.size() - 1], &two = levels[levels.size() - 2], &four = levels[levels.size() - 3];
  if (one[3] >= cutoff) return;
  const double peak_wanted = rounded(cutoff / 0.7);
  const auto lift = [](int alpha) { return uint8_t(std::min(cutoff + 12.0, rounded(5.2 * alpha))); };
  constexpr std::array<size_t, 4> starts = {3, 11, 35, 43};
  for (size_t tile = 0; tile < 4; tile++) {
    if (!coverage[tile]) continue;
    uint8_t& own = two[tile * 4 + 3];
    if (own < cutoff) own = lift(own);
    const std::array<size_t, 4> samples = {starts[tile], starts[tile] + 4, starts[tile] + 16, starts[tile] + 20};
    int peak = 0;
    for (const size_t i : samples) peak = std::max<int>(peak, four[i]);
    if (peak == 0 || peak >= peak_wanted) continue;
    const double gain = std::min(1.6, peak_wanted / peak);
    for (const size_t i : samples) four[i] = uint8_t(rounded(four[i] * gain));
  }
  one[3] = lift(one[3]);
}

// Compares the height with the surface around it at three scales. The picture repeats on all sides.
void bakeCavities(const std::vector<float>& height, Bytes& orm, int n) {
  const int mask = n - 1;
  const int steps[] = {1, std::max(2, n >> 8), std::max(4, n >> 6)};
  const auto at = [&](int x, int y) { return double(height[size_t(y & mask) * size_t(n) + size_t(x & mask)]); };
  inBands(0, n, [&](int from, int to) {
    for (int y = from, i = from * n; y < to; y++)
      for (int x = 0; x < n; x++, i++) {
        double occlusion = 0;
        for (const int d : steps) {
          const double near = (at(x - d, y) + at(x + d, y) + at(x, y - d) + at(x, y + d)) * 0.25;
          occlusion += clamp((near - at(x, y)) * n * 0.013 / d) * 0.22;
        }
        uint8_t& open = orm[size_t(i) * 4];
        open = toByte(open * (1 - occlusion));
      }
  });
}

}  // namespace

std::vector<Bytes> foliageMips(const Bytes& texels, int size, bool is_tree) {
  std::array<int, 4> coverage{};
  for (int y = 0; y < size; y++)
    for (int x = 0; x < size; x++)
      if (texels[(size_t(y) * size + x) * 4 + 3] >= cutoff) coverage[size_t(x >= size / 2) + 2 * size_t(y >= size / 2)]++;
  std::vector<Bytes> levels;
  for (int n = size / 2; n >= 1; n /= 2) {
    levels.push_back(halved(levels.empty() ? texels : levels.back(), n));
    if (levels.size() > 1 && n >= 2)
      for (int tile = 0; tile < 4; tile++)
        preserve(levels[levels.size() - 2], n * 2, tile, 4.0 * coverage[size_t(tile)] / (double(size) * size));
  }
  if (is_tree && std::ranges::any_of(coverage, [](int count) { return count > 0; })) retainCrown(levels, coverage);
  return levels;
}

Maps finishMaps(Canvas canvas, Surface surface, bool is_tree) {
  const int n = canvas.n;
  const bool is_wood = surface != Surface::leaf;
  const double relief = is_wood ? 0.008 : 0.009;
  const auto at = [&](int x, int y) { return double(canvas.height[size_t(y) * n + x]); };
  Bytes normal(size_t(n) * n * 4);
  inBands(0, n, [&](int from, int to) {
    for (int y = from, i = from * n * 4; y < to; y++)
      for (int x = 0; x < n; x++, i += 4) {
        const double dx = (at((x + n - 1) % n, y) - at((x + 1) % n, y)) * n * relief;
        const double dy = (at(x, (y + n - 1) % n) - at(x, (y + 1) % n)) * n * relief;
        const double f = 127 / std::sqrt(dx * dx + dy * dy + 1);
        normal[size_t(i)] = toByte(128 + dx * f);
        normal[size_t(i) + 1] = toByte(128 + dy * f);
        normal[size_t(i) + 2] = toByte(128 + f);
        normal[size_t(i) + 3] = 255;
      }
  });
  if (is_wood) bakeCavities(canvas.height, canvas.orm, n);
  // Alpha carries the height, whatever is cut out of the leaf.
  else
    for (size_t i = 0; i < canvas.height.size(); i++) canvas.orm[i * 4 + 3] = toByte(255 * clamp(canvas.height[i]));
  Maps maps;
  if (!is_wood) maps.albedo.smaller = foliageMips(canvas.albedo, n, is_tree);
  maps.albedo.size = maps.normal.size = maps.orm.size = n;
  maps.albedo.texels = std::move(canvas.albedo);
  maps.normal.texels = std::move(normal);
  maps.orm.texels = std::move(canvas.orm);
  return maps;
}

Maps plainMaps() { return {{1, {255, 255, 255, 255}, {}}, {1, {128, 128, 255, 255}, {}}, {1, {255, 255, 0, 255}, {}}}; }

}  // namespace treegen
