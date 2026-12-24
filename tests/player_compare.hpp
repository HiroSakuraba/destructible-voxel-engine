#pragma once
// Shared by the tests that hold the Vulkan player's picture against the CPU player's.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

#include "dve/player/player_renderer.hpp"
#include "dve/polygon_asset.hpp"

namespace dve::testing {

inline void require(bool condition, const std::string& message) { if (!condition) throw std::runtime_error(message); }

inline void save(const std::string& name, const player::Rgba8Image& image) {
    const char* folder = std::getenv("DVE_PLAYER_SURFACES_DIR");
    if (folder == nullptr) return;
    std::ofstream out(std::filesystem::path(folder) / (name + ".ppm"), std::ios::binary);
    out << "P6\n" << image.width << ' ' << image.height << "\n255\n";
    for (std::size_t i = 0; i < image.pixels.size(); i += 4U) out.write(reinterpret_cast<const char*>(image.pixels.data() + i), 3);
}

// Edges are drawn a little differently by the two (one sample a pixel, half a pixel's rounding), so besides the
// average the 95th percentile counts, not the worst pixel. Grainy light is compared as averages over blocks of pixels.
struct Gap { double mean{}, most{}; };
inline Gap gap(const player::Rgba8Image& a, const player::Rgba8Image& b, std::uint32_t block = 1U) {
    Gap out;
    std::vector<double> all;
    for (std::uint32_t y = 0; y + block <= a.height; y += block)
        for (std::uint32_t x = 0; x + block <= a.width; x += block)
            for (std::uint32_t c = 0; c < 3U; ++c) {
                double sum = 0.0;
                for (std::uint32_t j = 0; j < block; ++j)
                    for (std::uint32_t i = 0; i < block; ++i) {
                        const std::size_t at = ((static_cast<std::size_t>(y) + j) * a.width + x + i) * 4U + c;
                        sum += int(a.pixels[at]) - int(b.pixels[at]);
                    }
                all.push_back(std::abs(sum) / (static_cast<double>(block) * block));
                out.mean += all.back();
            }
    out.mean /= static_cast<double>(all.size());
    std::nth_element(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(all.size() * 95U / 100U), all.end());
    out.most = all[all.size() * 95U / 100U];
    return out;
}

inline CookedPolygonAsset ball(float radius, const VoxelMaterialDefinition& material) {
    CookedPolygonAsset a;
    constexpr int kAround = 96, kUp = 48;
    for (int j = 0; j <= kUp; ++j)
        for (int i = 0; i <= kAround; ++i) {
            const float u = static_cast<float>(i) / kAround, v = static_cast<float>(j) / kUp;
            const float p = u * 2.0F * std::numbers::pi_v<float>, t = v * std::numbers::pi_v<float>;
            PolygonVertex x;
            x.normal = {std::sin(t) * std::cos(p), std::cos(t), std::sin(t) * std::sin(p)};
            x.position = {x.normal.x * radius, x.normal.y * radius, x.normal.z * radius};
            x.tangent = {-std::sin(p), 0.0F, std::cos(p), 1.0F};
            x.texcoord = {u, v};
            a.vertices.push_back(x);
        }
    const auto at = [](int i, int j) { return static_cast<std::uint32_t>(j * (kAround + 1) + i); };
    for (int j = 0; j < kUp; ++j)
        for (int i = 0; i < kAround; ++i) {
            if (j > 0) a.indices.insert(a.indices.end(), {at(i, j), at(i + 1, j), at(i + 1, j + 1)});
            if (j < kUp - 1) a.indices.insert(a.indices.end(), {at(i, j), at(i + 1, j + 1), at(i, j + 1)});
        }
    PolygonSubmesh s;
    s.firstIndex = 0U; s.indexCount = static_cast<std::uint32_t>(a.indices.size()); s.materialIndex = 0U;
    a.submeshes.push_back(s);
    a.materials.push_back(material);
    a.materialBindings.emplace_back();
    a.bounds.minimum = {-radius, -radius, -radius}; a.bounds.maximum = {radius, radius, radius};
    a.contentHash = polygon_asset_content_hash(a);
    return a;
}

} // namespace dve::testing
