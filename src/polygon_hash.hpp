#pragma once

#include "dve/polygon_asset.hpp"

namespace dve::detail {
// Preserve the serialized asset hash while reusing the portion preceding
// vertex data. The prefix belongs to one immutable material/texture set.
std::uint64_t polygon_material_prefix(const CookedPolygonAsset& asset) noexcept;
std::uint64_t polygon_geometry_hash(const CookedPolygonAsset& asset, std::uint64_t prefix) noexcept;
}
