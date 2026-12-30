#pragma once
#include "dve/editor_polygon.hpp"
#include "dve/material_displacement.hpp"
#include <span>

namespace dve::editor {
enum class MeshBoolean : std::uint8_t { Union, Difference, ReverseDifference, Intersection };
[[nodiscard]] bool mesh_boolean_available() noexcept;
[[nodiscard]] PolygonEditResult boolean_editor_polygons(const EditorDocument&,EditorObjectId a,EditorObjectId b,MeshBoolean);
struct TopologyDiagnostics {
    std::size_t boundaries{},nonmanifold{},degenerate{},inconsistentWinding{};
    std::set<std::uint64_t> problemEdges;
};
[[nodiscard]] TopologyDiagnostics diagnose_polygon_topology(const CookedPolygonAsset&);
enum class TopologyEdit : std::uint8_t { Subdivide, SplitEdges, FlipDiagonal, BridgeLoops, CapBoundaries, HardNormals, SmoothNormals, BevelConvexEdges };
[[nodiscard]] PolygonEditResult edit_polygon_topology(const CookedPolygonAsset&,const PolygonSelection&,TopologyEdit,float amount=.5F);
// Append-only boundary tools with explicit attribute, corner, edge and authored-face provenance.
[[nodiscard]] PolygonFaceEditResult edit_polygon_boundaries(const CookedPolygonAsset&,const PolygonSelection&,
    TopologyEdit,const SubdivisionSettings* authored=nullptr);
enum class BevelOffsetType : std::uint8_t { Fractional, Absolute };
struct EdgeBevelSettings {
    float width{0.2F};
    BevelOffsetType offsetType{BevelOffsetType::Fractional};
    bool worldSpace{true};
    std::uint32_t segments{1};
    float depth{1.0F}; // 0 = flat chamfer; 1 = circular convex profile
    bool autoFit{true}; // conservative shortest-edge width cap
    float smoothingAngle{30.0F};
};
// Explicit reconstruction and provenance: closed convex solids, straight open crease chains,
// and straight open boundary chains. Open quad domains retain non-affine UV/color fields
// and split triangle attributes. One complete collinear split crease is supported per
// closed-convex edit. Partial chains and unsupported endpoint/corner joins refuse atomically.
[[nodiscard]] PolygonFaceEditResult bevel_authored_editor_edges(const CookedPolygonAsset&,const PolygonSelection&,
    const EdgeBevelSettings&,Float3 objectScale={1,1,1},const SubdivisionSettings* authored=nullptr);
[[nodiscard]] PolygonEditResult bevel_convex_editor_edges(const CookedPolygonAsset&,const PolygonSelection&,
    const EdgeBevelSettings&,Float3 objectScale={1,1,1});
// Compatibility overload: original mesh-local bisector-plane offset and flat chamfer.
[[nodiscard]] PolygonEditResult bevel_convex_editor_edges(const CookedPolygonAsset&,const PolygonSelection&,float width);
[[nodiscard]] PolygonEditResult convex_editor_hull(EditorObjectId,std::span<const Float3>);
struct PolygonUvAuthoring {
    bool enabled{true};
    std::uint64_t layoutHash{};
    std::array<std::set<std::uint64_t>,2> seams;
    std::array<std::set<std::uint32_t>,2> pins;
};
[[nodiscard]] std::vector<std::uint32_t> polygon_geometric_vertices(const CookedPolygonAsset&);
[[nodiscard]] std::uint64_t polygon_uv_layout_hash(const CookedPolygonAsset&);
[[nodiscard]] std::optional<PolygonUvAuthoring> read_polygon_uv_authoring(const EditorObject&,std::string* error=nullptr);
// Returns the encoded after record, or an empty string when no saved component exists.
// Retired seams/pins without supported lineage refuse the edit instead of silently clearing.
[[nodiscard]] std::optional<PolygonUvAuthoring> remap_polygon_uv_authoring(const PolygonUvAuthoring&,
    const CookedPolygonAsset& after, const PolygonTopologyLineage&, std::string* error=nullptr);
[[nodiscard]] std::optional<std::string> remap_polygon_uv_authoring_record(const EditorObject&,
    const CookedPolygonAsset& after, const PolygonTopologyLineage&, std::string* error=nullptr);
[[nodiscard]] std::unique_ptr<IEditorCommand> make_polygon_uv_authoring_command(
    EditorDocument&,const EditorObject&,const PolygonUvAuthoring&,std::string* error=nullptr);
[[nodiscard]] std::vector<std::set<std::uint32_t>> polygon_uv_islands(
    const CookedPolygonAsset&,std::uint32_t channel=0,const std::set<std::uint64_t>& seams={});
enum class UvEdit : std::uint8_t {
    Translate, Rotate, Scale, Split, Stitch, Unwrap, Pack, AutoPack, FlipU, FlipV,
    MatchDensity, AlignIslandU, AlignIslandV, StraightenU, StraightenV
};
// Density uses physically scaled surface area and physical texel area, not
// bounding rectangles. Report per-chart values because two islands can have
// different density even when their combined ratio looks correct.
struct UvDensityChart {
    std::size_t faces{};
    double geometricAreaSquareMeters{};
    double uvArea{};
    double texelsPerMeter{};
};
struct UvDensityReport {
    std::vector<UvDensityChart> charts;
    double texelsPerMeter{}; // area-weighted aggregate across selected complete charts
    double geometricAreaSquareMeters{};
    double uvArea{};
    std::string error;
    [[nodiscard]] explicit operator bool() const noexcept { return error.empty() && !charts.empty(); }
};
struct UvEditSettings {
    Float2 vector{}; Float2 pivot{.5F,.5F}; float angle{}; float padding{.02F};
    std::uint32_t channel{}; std::map<std::uint32_t,Float2> pins;
    std::set<std::uint64_t> seams;
    Float3 objectScale{1,1,1}; // object-local meters multiplied by the authored axis scale
    std::uint32_t textureWidth{1024},textureHeight{1024};
    float targetTexelsPerMeter{512.0F};
};
[[nodiscard]] UvDensityReport measure_polygon_uv_density(
    const CookedPolygonAsset&, const std::set<std::uint32_t>& corners,
    const UvEditSettings& = {});
// IDs identify triangle corners (face*3+corner), so shared vertex attributes never pull an
// unselected face through a UV edit. UV0 and UV1 are independent.
[[nodiscard]] PolygonEditResult edit_polygon_uv(const CookedPolygonAsset&,const std::set<std::uint32_t>& corners,UvEdit,const UvEditSettings& = {});
// Authoring-time bake of material height displacement into the mesh itself:
// the permanent counterpart of the runtime build_displaced_polygon_asset.
// Whole-mesh operation. Every material is displaced from its bound height
// texture through the runtime path's own conventions — red-channel bilinear
// sampling with the binding's sampler and mapping transform, offset
// (height - midpoint) * strengthMeters along the vertex normal, and
// UV-preserving midpoint subdivision. Normals and tangents are rebuilt on
// the result, so the baked mesh renders and voxelizes like authored geometry.
struct MeshDisplacementBakeSettings {
    float strengthMeters{0.02F};
    float midpoint{0.5F};
    std::uint32_t subdivisionLevels{2};
    std::uint64_t maximumVertices{1000000};
};
struct MeshDisplacementBakeResult {
    PolygonEditResult polygon;
    PolygonDisplacementStats stats{};
    [[nodiscard]] explicit operator bool() const noexcept { return bool(polygon); }
};
[[nodiscard]] MeshDisplacementBakeResult bake_editor_mesh_displacement(
    const CookedPolygonAsset& source,const MeshDisplacementBakeSettings& settings);
} // namespace dve::editor
