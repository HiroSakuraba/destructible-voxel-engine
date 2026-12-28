#include "dve/mapsynth.hpp"
#include "dve/voxel_textures.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace dve {
std::vector<std::uint16_t> read_mapsynth_unorm16(const std::filesystem::path&, std::uint32_t);

std::vector<float> read_mapsynth_edges(const std::filesystem::path& path, std::uint32_t side) {
    const auto codes = read_mapsynth_unorm16(path,side);
    std::vector<float> result;
    result.reserve(codes.size());
    for (auto code : codes) result.push_back((float(code)/65535.0F-0.5F)*0.02F);
    return result;
}

namespace {
struct Point {
    unsigned x, y;
};

struct Tile {
    unsigned side;
    float width;
    std::vector<float> heights, edges, errors;
    std::vector<std::uint32_t> indices;
    CookedPolygonAsset& mesh;
    const MapSynthReliefOptions& options;

    unsigned offset(Point p) const { return p.y*(side+1)+p.x; }
    unsigned sample(Point p) const { return (p.y%side)*side+p.x%side; }
    float height(Point p) const { return heights[sample(p)]; }
    bool edge(Point p) const {
        return !edges.empty() && std::abs(edges[sample(p)]) < options.edgeBandMeters;
    }
    static Point mid(Point a,Point b) { return {(a.x+b.x)/2,(a.y+b.y)/2}; }
    static unsigned leg(Point a,Point c) {
        return std::max(a.x,c.x)-std::min(a.x,c.x)+std::max(a.y,c.y)-std::min(a.y,c.y);
    }

    // Both triangles sharing a hypotenuse write the same split decision.
    // Propagate child errors before emitting anything to avoid T junctions.
    void measure(Point a,Point b,Point c,unsigned depth) {
        const auto span = leg(a,c);
        if (span == 1) return;
        const auto m = mid(a,b);
        if (depth) {
            measure(c,a,m,depth-1);
            measure(b,c,m,depth-1);
            return;
        }
        float error = std::abs(height(m)-(height(a)+height(b))*0.5F);
        const bool border = (a.x==b.x && (a.x==0 || a.x==side)) ||
                            (a.y==b.y && (a.y==0 || a.y==side));
        if (border || (span>2 && (edge(a) || edge(b) || edge(m))))
            error = std::max(error, options.toleranceMeters*2);
        if (leg(c,m)>1) {
            error = std::max(error,errors[offset(mid(c,a))]);
            error = std::max(error,errors[offset(mid(b,c))]);
        }
        auto& shared = errors[offset(m)];
        shared = std::max(shared,error);
    }

    std::uint32_t vertex(Point p) {
        auto& index = indices[offset(p)];
        if (index == UINT32_MAX) {
            const float u = float(p.x)/side, v = float(p.y)/side;
            index = static_cast<std::uint32_t>(mesh.vertices.size());
            PolygonVertex vert;
            vert.position = {(u-0.5F)*width,(0.5F-v)*width,height(p)};
            vert.normal = {0,0,1};
            vert.tangent = {1,0,0,-1};
            vert.texcoord = {u,v};
            mesh.vertices.push_back(vert);
        }
        return index;
    }

    void emit(Point a,Point b,Point c) {
        const auto m = mid(a,b);
        if (leg(a,c)>1 && errors[offset(m)]>options.toleranceMeters) {
            emit(c,a,m);
            emit(b,c,m);
            return;
        }
        mesh.indices.insert(mesh.indices.end(),{vertex(a),vertex(b),vertex(c)});
    }

    void build() {
        const Point a{0,0}, b{side,side}, c{side,0}, d{0,side};
        // Finish both sides of each shared edge before processing its parents.
        for (unsigned depth=2*std::countr_zero(side); depth>0; --depth) {
            measure(a,b,c,depth-1);
            measure(b,a,d,depth-1);
        }
        emit(a,b,c);
        emit(b,a,d);
    }
};

void finish(CookedPolygonAsset& mesh, float width, float depth) {
    mesh.bounds = {{-width/2,-width/2,-depth/2},{width/2,width/2,depth/2}};
    mesh.submeshes = {{"MapSynth",0,static_cast<std::uint32_t>(mesh.indices.size()),0}};
    mesh.contentHash = polygon_asset_content_hash(mesh);
    const auto valid = validate_polygon_asset(mesh);
    if (!valid) throw std::runtime_error(valid.message);
}

void flat_tile(CookedPolygonAsset& mesh, float width, unsigned grid, const VoxelNormalMap* color) {
    for (unsigned y=0; y<=grid; ++y) {
        for (unsigned x=0; x<=grid; ++x) {
            const float u=float(x)/grid, v=float(y)/grid;
            PolygonVertex vertex;
            vertex.position = {(u-0.5F)*width,(0.5F-v)*width,0};
            vertex.normal = {0,0,1};
            vertex.tangent = {1,0,0,-1};
            vertex.texcoord = {u,v};
            if (color) {
                const float mip = std::log2(float(color->width)/grid);
                vertex.color = sample_voxel_image(*color,u,v,mip);
            }
            mesh.vertices.push_back(vertex);
            if (x && y) {
                const auto b=y*(grid+1)+x, a=b-grid-2;
                mesh.indices.insert(mesh.indices.end(),{a,b,a+1,b,a,b-1});
            }
        }
    }
}
} // namespace

std::array<CookedPolygonAsset,3> bake_mapsynth_lods(
    const VoxelMaterialDefinition& surface, const std::filesystem::path& displacement,
    const MapSynthReliefOptions& options) {
    if (!surface.baseColorMap || !surface.normalMap || !surface.ormMap || !surface.heightMap)
        throw std::runtime_error("relief requires a complete MapSynth set");
    const auto side=surface.baseColorMap->width;
    if (!std::has_single_bit(side) || side<2 || side>1024)
        throw std::runtime_error("relief requires a power-of-two tile from 2 to 1024 pixels");
    if (!(options.depthMeters>0 && options.depthMeters<=surface.textureTileMeters &&
          options.toleranceMeters>0 && options.toleranceMeters<=options.depthMeters &&
          options.edgeBandMeters>0 && options.edgeBandMeters<=0.01F))
        throw std::runtime_error("invalid relief depth, tolerance or edge band");
    const auto raw = read_mapsynth_unorm16(displacement,side);
    const float width=surface.textureTileMeters;
    std::array<CookedPolygonAsset,3> levels;
    for (auto& mesh : levels) {
        mesh.materials.resize(1);
        mesh.materialBindings.resize(1);
    }
    const auto count = (side+1)*(side+1);
    Tile tile{side,width,{}, {},std::vector<float>(count),
              std::vector<std::uint32_t>(count,UINT32_MAX),levels[0],options};
    tile.heights.reserve(raw.size());
    for (auto value : raw) tile.heights.push_back((float(value)/65535.0F-0.5F)*options.depthMeters);
    if (!options.masonryEdges.empty()) tile.edges=read_mapsynth_edges(options.masonryEdges,side);
    tile.build();
    flat_tile(levels[1],width,1,nullptr);
    flat_tile(levels[2],width,std::min(8U,side),surface.baseColorMap.get());
    auto mapped=surface;
    mapped.heightMap.reset();
    for (auto& mesh : std::span(levels).first(2)) {
        std::string error;
        // Bind the shared maps after initializing valid geometry.
        finish(mesh,width,options.depthMeters);
        if (!apply_mapsynth(mesh,0,mapped,&error)) throw std::runtime_error(error);
        mesh.materialBindings[0].mapping.mappingMode=MaterialMappingMode::UV0;
        finish(mesh,width,options.depthMeters);
    }
    levels[2].materials[0].baseColor={1,1,1,1};
    levels[2].materials[0].roughness=surface.ormMap->mips.back().rgba8[1]/255.0F;
    finish(levels[2],width,options.depthMeters);
    return levels;
}
} // namespace dve
