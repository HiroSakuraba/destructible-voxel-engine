// Forge sends a cubic mask in Y,Z,X order (Y up) via the job directory.
// Reuse DVE's mesh, relief and voxel writers. Verify assets before publishing.
#include "dve/dvox.hpp"
#include "dve/polygon_asset.hpp"
#include "inverse_optics_internal.hpp"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

#include "dve/manufacturing.hpp"
#include <algorithm>
#include <array>
#include <iterator>
#include <string_view>
#include <vector>

namespace {
using namespace dve;

void read_cells(const char *path, optics::Bytes &bytes) {
    std::ifstream f(path, std::ios::binary);
    if (!f.read(reinterpret_cast<char *>(bytes.data()), bytes.size()) || f.peek() != EOF)
        throw std::runtime_error("Invalid workpiece or mask size");
}

int solve_front() {
    unsigned n{};
    float pitch{};
    if (!(std::ifstream("front.txt") >> n >> pitch) || !n || n>256)
        throw std::runtime_error("Invalid front job");
    const unsigned count=n*n*n;
    optics::Bytes sources(count);
    read_cells("sources.raw",sources);
    std::vector<float> speed(count);
    std::ifstream file("speed.f32",std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(speed.data()),count*sizeof(float)) || file.peek()!=EOF)
        throw std::runtime_error("Invalid front speed grid");
    const auto result=manufacturing::arrival_times(n,speed,sources,pitch);
    std::ofstream out("arrival.f32",std::ios::binary);
    out.write(reinterpret_cast<const char*>(result.data()),count*sizeof(float));
    out.close();
    if (!out) throw std::runtime_error("Could not save arrival map");
    return 0;
}

// One transaction per temporary directory, with an immutable input.
int process_step() {
    std::ifstream job("step.txt");
    unsigned n{}, feed{}, target{};
    std::string op;
    manufacturing::Step s;
    if (!(job >> n >> op >> s.layers >> s.radius >> feed >> target >> s.seed) || n < 8 || n > 256 ||
        feed > manufacturing::materials || target > manufacturing::materials)
        throw std::runtime_error("Invalid manufacturing step");
    s.process = op;
    s.material = static_cast<MaterialId>(feed);
    s.target = static_cast<MaterialId>(target);
    optics::Bytes cells(n * n * n), mask(n * n);
    read_cells("solid.raw", cells);
    read_cells("mask.raw", mask);
    const auto delta = manufacturing::apply(cells, n, mask, s);
    std::ofstream out("result.raw", std::ios::binary);
    out.write(reinterpret_cast<const char *>(cells.data()), cells.size());
    out.close();
    if (!out)
        throw std::runtime_error("Failed to write workpiece");
    std::cout << delta.added << ' ' << delta.removed << ' ' << delta.refinished << '\n';
    return 0;
}

VoxelMaterialDefinition finish(MaterialId id) {
    struct Stock {
        const char *name;
        Float4 color;
        float density;
    };
    static constexpr Stock types[] = {
        {"Bronze", {.38F, .16F, .05F, 1}, 8500},  {"Steel", {.45F, .50F, .56F, 1}, 7850},
        {"Copper", {.82F, .32F, .15F, 1}, 8960},  {"Gold", {.97F, .66F, .16F, 1}, 19300},
        {"Glass", {.42F, .81F, .87F, 1}, 2500},   {"Polymer", {.12F, .36F, .64F, 1}, 1200},
        {"Silicon", {.18F, .20F, .31F, 1}, 2330}, {"Resist", {.54F, .10F, .42F, 1}, 1100},
        {"Mold", {.42F, .36F, .29F, 1}, 1800}};
    static_assert(std::size(types) == manufacturing::materials);
    const auto base = manufacturing::base(id);
    const auto &stock = types[base - 1];
    const int surface = (id - 1) / manufacturing::materials;
    VoxelMaterialDefinition m;
    m.name = std::string(stock.name) + (surface == 1 ? " matte" : surface == 2 ? " polished" : "");
    m.baseColor = stock.color;
    m.densityKilogramsPerCubicMeter = stock.density;
    m.metallic = base <= manufacturing::gold ? 1.F : 0.F;
    m.roughness = surface == 1 ? .82F : surface == 2 ? .045F : .36F;
    if (base == manufacturing::glass) {
        m.transmission = surface == 1 ? .38F : .94F;
        m.indexOfRefraction = 1.52F;
        m.blendMode = MaterialBlendMode::Translucent;
    }
    return m;
}
// Preserve known Forge finishes. A caller-selected stock replaces outside palettes.
int import_stock() {
    unsigned fallback{};
    if (!(std::ifstream("stock.txt") >> fallback) || !fallback || fallback > manufacturing::materials)
        throw std::runtime_error("Invalid stock material");
    const auto src = read_dvox("stock.dvox", 128ULL * 1024 * 1024);
    if (!src.success)
        throw std::runtime_error(src.error);
    const auto &obj = src.asset.object;
    const auto b = obj.occupied_bounds();
    if (!b.valid)
        throw std::runtime_error("Empty voxel asset");
    const auto extent = [](int a, int z) {
        const auto count = 1LL + z - a;
        if (count < 1 || count > 256)
            throw std::runtime_error("Part exceeds 256 cells on one axis");
        return int(count);
    };
    const int w = extent(b.minimum.x, b.maximum.x), h = extent(b.minimum.y, b.maximum.y),
              d = extent(b.minimum.z, b.maximum.z);
    const int n = std::min(256, std::max({32, w + 8, h + 8, d + 8}));
    std::array<MaterialId, 256> ids{};
    ids.fill(static_cast<MaterialId>(fallback));
    ids[0] = 0;
    for (MaterialId slot = 1; slot <= 3 * manufacturing::materials; ++slot) {
        const auto name = finish(slot).name;
        for (unsigned i = 1; i < src.asset.materials.size() && i < ids.size(); ++i)
            if (src.asset.materials[i].name == name)
                ids[i] = slot;
    }
    optics::Bytes grid(n * n * n);
    for (int y = 0; y < h; ++y)
        for (int z = 0; z < d; ++z)
            for (int x = 0; x < w; ++x) {
                const auto id = obj.material_at({b.minimum.x + x, b.minimum.y + y, b.minimum.z + z});
                grid[((y + std::min(2, n - h)) * n + z + (n - d) / 2) * n + x + (n - w) / 2] = ids[id];
            }
    std::ofstream out("result.raw", std::ios::binary);
    out.write(reinterpret_cast<const char *>(grid.data()), grid.size());
    out.close();
    if (!out)
        throw std::runtime_error("Cannot stage stock");
    std::cout.precision(10);
    std::cout << n << ' ' << 1000.0 * n * src.asset.voxelSizeMeters << '\n';
    return 0;
}
} // namespace

int main(int argc, char **argv) try {
    if (argc == 2 && std::string_view(argv[1]) == "--arrival")
        return solve_front();
    if (argc == 2 && std::string_view(argv[1]) == "--process")
        return process_step();
    if (argc == 2 && std::string_view(argv[1]) == "--stock")
        return import_stock();
    const bool part = argc == 2 && std::string_view(argv[1]) == "--part";
    if (argc != 1 && !part)
        throw std::runtime_error("Unknown export option");
    using namespace dve;
    unsigned n{};
    float widthMm{};
    bool polygon{}, voxel{}, relief{}, printPlate{};
    std::ifstream job("geometry.txt");
    if (!(job >> n >> widthMm >> polygon >> voxel >> relief >> printPlate) || n < 8 || n > 256 ||
        !(widthMm >= 1 && widthMm <= 5000))
        throw std::runtime_error("Invalid geometry settings");
    const float pitch = widthMm / (1000.F * n);
    optics::Bytes solid;
    if (part && (relief || printPlate))
        throw std::runtime_error("Invalid workpiece flags");
    if (voxel || ((polygon || printPlate) && !relief)) {
        solid.resize(n * n * n);
        read_cells("solid.raw", solid);
        if (*std::max_element(solid.begin(), solid.end()) > (part ? 3 * manufacturing::materials : 1))
            throw std::runtime_error("Unknown material ID");
    }
    if (voxel) {
        CookedVoxelAsset vox;
        vox.voxelSizeMeters = pitch;
        auto &air = vox.materials.emplace_back();
        air.name = "Air";
        air.baseColor = {0, 0, 0, 0};
        air.structural = false;
        air.densityKilogramsPerCubicMeter = 0;
        if (part) {
            for (MaterialId i = 1; i <= 3 * manufacturing::materials; ++i)
                vox.materials.push_back(finish(i));
        } else {
            auto &metal = vox.materials.emplace_back();
            metal.name = "Shadow bronze";
            metal.baseColor = {.24F, .12F, .06F, 1};
            metal.metallic = .8F;
            metal.roughness = .35F;
            metal.densityKilogramsPerCubicMeter = 8500;
        }
        for (unsigned i = 0; i < solid.size(); ++i)
            if (solid[i])
                vox.object.set_voxel({int(i % n) - int(n / 2), int(i / (n * n)), int(i / n % n) - int(n / 2)},
                                     solid[i]);
        std::string error;
        if (!write_dvox("design.dvox", vox, {}, &error))
            throw std::runtime_error(error);
        const auto check = read_dvox("design.dvox");
        if (!check.success || check.asset.object.occupied_voxel_count() != vox.object.occupied_voxel_count())
            throw std::runtime_error("Voxel verification failed: " + check.error);
    }
    if (polygon || printPlate) {
        ImportedMesh mesh;
        if (relief) {
            optics::Grid heights(n * n);
            for (auto &h : heights)
                if (!(job >> h) || !(h > 0 && h <= 5000))
                    throw std::runtime_error("Invalid relief thickness");
            mesh = optics::plate(heights, n, widthMm * .001F, "Inverse relief");
            if (printPlate)
                optics::stl("design.stl", mesh);
        } else
            mesh = optics::shell(solid, n, pitch, {});
        if (polygon) {
            std::vector<ImportedMaterial> palette;
            if (part) {
                mesh.name = "Forge workpiece";
                for (MaterialId id = 1; id <= 3 * manufacturing::materials; ++id) {
                    const auto m = finish(id);
                    auto &entry = palette.emplace_back();
                    entry.name = m.name;
                    entry.baseColorFactor = m.baseColor;
                    entry.roughnessFactor = m.roughness;
                    entry.metallicFactor = m.metallic;
                    entry.transmissionFactor = m.transmission;
                    entry.ior = m.indexOfRefraction;
                    if (m.transmission > 0)
                        entry.alphaMode = ImportedAlphaMode::Blend;
                }
            }
            std::array<unsigned, 3 * manufacturing::materials> expected{};
            if (part) {
                for (const auto &t : mesh.triangles)
                    expected.at(t.materialIndex) += 3;
            }
            optics::meshFile("design.dmesh", std::move(mesh), false, std::move(palette));
            const auto check = read_dmesh("design.dmesh");
            if (!check)
                throw std::runtime_error("Mesh verification failed: " + check.error);
            if (part) {
                decltype(expected) actual{};
                for (const auto &group : check.asset.submeshes) {
                    actual.at(group.materialIndex) += group.indexCount;
                    const auto &m = check.asset.materials.at(group.materialIndex);
                    const auto ref = finish(static_cast<MaterialId>(group.materialIndex + 1));
                    if (m.name != ref.name || std::abs(m.roughness - ref.roughness) > .001F ||
                        std::abs(m.transmission - ref.transmission) > .001F)
                        throw std::runtime_error("Mesh material mismatch");
                }
                if (actual != expected)
                    throw std::runtime_error("Mesh surface groups changed during export");
            }
        }
    }
    return 0;
} catch (const std::exception &ex) {
    std::cerr << ex.what() << '\n';
    return 1;
}
